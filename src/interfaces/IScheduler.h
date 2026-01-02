#pragma once

#include <cstdint>
#include <memory>
#include <string>

/**
 * @brief Scheduling configuration parameters
 */
struct SchedulingConfig {
    std::string task_name;            // Task name (from config file)
    int period_ms;                    // Task period in milliseconds
    int priority;                     // SCHED_FIFO priority (1-99)
    double offset_for_phase_ms;       // Phase offset in milliseconds
    int hyper_period_ms;              // Hyper-period in milliseconds (default 6600)
    std::string sched_type;           // "fifo" or "deadline"
    double runtime_ratio;             // DEADLINE runtime ratio (default 0.8)

    SchedulingConfig()
        : task_name(""), period_ms(100), priority(99), offset_for_phase_ms(0.0),
          hyper_period_ms(6600), sched_type("fifo"), runtime_ratio(0.8) {}
};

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
     * @return Arrival time in microseconds (the absolute time when task woke up)
     */
    virtual uint64_t waitNextCycle(double offset_ms = 0.0) = 0;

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