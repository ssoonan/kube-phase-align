#pragma once

#include <cstdint>
#include <memory>

// Forward declarations
struct SchedulingConfig;

/**
 * @brief Interface for task schedulers
 *
 * Supports different scheduling policies including SCHED_FIFO and SCHED_DEADLINE
 */
class IScheduler {
public:
    virtual ~IScheduler() = default;

    /**
     * @brief Initialize the scheduler with given configuration
     * @param config Scheduling configuration parameters
     * @return true if initialization successful, false otherwise
     */
    virtual bool initialize(const SchedulingConfig& config) = 0;

    /**
     * @brief Wait for the next task execution cycle
     * @param offset_ms Optional phase offset in milliseconds
     * @return true if wait successful, false on error
     */
    virtual bool waitNextCycle(double offset_ms = 0.0) = 0;

    /**
     * @brief Set deadline for SCHED_DEADLINE policy
     * @param deadline_ns Deadline in nanoseconds
     */
    virtual void setDeadline(uint64_t deadline_ns) = 0;

    /**
     * @brief Set task priority
     * @param priority Task priority (1-99 for real-time)
     */
    virtual void setPriority(int priority) = 0;

    /**
     * @brief Set CPU core affinity
     * @param core CPU core number (optional, -1 for no affinity)
     */
    virtual void setCoreAffinity(int core) = 0;

    /**
     * @brief Check if scheduler supports real-time capabilities
     * @return true if real-time capable, false otherwise
     */
    virtual bool isRealtimeCapable() const = 0;

    /**
     * @brief Get current cycle number
     * @return Current execution cycle
     */
    virtual uint64_t getCurrentCycle() const = 0;
};