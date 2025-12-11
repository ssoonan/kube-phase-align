#pragma once

#include <memory>
#include <string>
#include <vector>

// Forward declarations
struct TaskConfig;
class ICommunicator;
class ILogger;

/**
 * @brief Task types based on their role in the chain
 */
enum class TaskType {
    SOURCE,  ///< Output-only tasks (detection, sfm, lane, lidar-grabber)
    MIDDLE,  ///< Input-output tasks (localization, ekf)
    SINK     ///< Input-only tasks (planner)
};

/**
 * @brief Interface for task workloads
 *
 * Defines the execution behavior for different types of tasks
 */
class IWorkload {
public:
    virtual ~IWorkload() = default;

    /**
     * @brief Initialize the workload with given configuration
     * @param config Task configuration parameters
     * @return true if initialization successful, false otherwise
     */
    virtual bool initialize(const TaskConfig& config) = 0;

    /**
     * @brief Set communicator for this workload
     * @param communicator Shared pointer to communicator instance
     */
    virtual void setCommunicator(std::shared_ptr<ICommunicator> communicator) = 0;

    /**
     * @brief Set logger for this workload
     * @param logger Shared pointer to logger instance
     */
    virtual void setLogger(std::shared_ptr<ILogger> logger) = 0;

    /**
     * @brief Record arrival time for the first job
     *
     * This method is called BEFORE deferred initialization to record
     * the earliest possible arrival time without initialization overhead.
     * Only affects the first job - subsequent jobs calculate arrival time
     * in execute().
     */
    virtual void recordArrivalTime() = 0;

    /**
     * @brief Execute the main task workload
     *
     * This method implements the core task execution logic including:
     * - Data reception (for MIDDLE/SINK tasks)
     * - Execution simulation (delay_cycles)
     * - Data transmission (for SOURCE/MIDDLE tasks)
     * - Logging (all tasks)
     */
    virtual void execute() = 0;

    /**
     * @brief Get the task type
     * @return Task type (SOURCE, MIDDLE, SINK)
     */
    virtual TaskType getType() const = 0;

    /**
     * @brief Get task name
     * @return Task name string
     */
    virtual std::string getName() const = 0;

    /**
     * @brief Get chain ID(s) this task belongs to
     * @return Vector of chain IDs
     */
    virtual std::vector<int> getChainIds() const = 0;

    /**
     * @brief Check if task is ready to execute
     * @return true if ready, false if waiting for input
     */
    virtual bool isReady() const = 0;

    /**
     * @brief Shutdown and cleanup resources
     */
    virtual void shutdown() = 0;
};