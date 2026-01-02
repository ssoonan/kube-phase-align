#pragma once

#include "interfaces/IScheduler.h"
#include "core/TaskConfig.h"
#include <ctime>
#include <atomic>

/**
 * @brief SCHED_FIFO real-time scheduler implementation
 *
 * Implements real-time FIFO scheduling with hyper-period synchronization
 * and phase offset control, compatible with the original C implementation.
 */
class FIFOScheduler : public IScheduler {
private:
    // Configuration
    SchedulingConfig config_;

    // Scheduler state
    struct timespec first_job_arrival_time_;
    uint64_t period_ns_;
    uint64_t current_cycle_;
    bool initialized_;

    // Hyper-period parameters (matching original system)
    static constexpr uint64_t HYPER_PERIOD_MS = 6600;
    static constexpr uint64_t HYPER_PERIOD_NS = HYPER_PERIOD_MS * 1000000ULL;

public:
    FIFOScheduler();
    virtual ~FIFOScheduler() = default;

    // IScheduler interface implementation
    bool initialize(const SchedulingConfig& config) override;
    uint64_t waitNextCycle(double offset_ms = 0.0) override;
    void setDeadline(uint64_t deadline_ns) override;
    void setPriority(int priority) override;
    void setCoreAffinity(int core) override;
    bool isRealtimeCapable() const override;
    uint64_t getCurrentCycle() const override;

private:
    /**
     * @brief Setup SCHED_FIFO scheduling policy
     * @return true on success, false on error
     */
    bool setupRealtimeScheduling();

    /**
     * @brief Calculate next cycle absolute time
     * @param offset_ms Phase offset in milliseconds
     * @return Next cycle timespec
     */
    struct timespec calculateNextCycleTime(double offset_ms);

    /**
     * @brief Align to hyper-period boundary
     * @param current_time Current time
     * @param offset_ms Phase offset
     * @return Aligned timespec
     */
    struct timespec alignToHyperPeriod(const struct timespec& current_time, double offset_ms);

    /**
     * @brief Convert period in milliseconds to nanoseconds
     * @param period_ms Period in milliseconds
     * @return Period in nanoseconds
     */
    uint64_t periodToNanoseconds(int period_ms) const;
};