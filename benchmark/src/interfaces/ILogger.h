#pragma once

#include <string>
#include <cstdint>
#include <memory>

// Forward declarations
struct LoggingConfig;
struct TaskData;
struct MiddleTaskData;
struct E2EData;

/**
 * @brief Interface for task logging systems
 *
 * Supports different logging backends (async UDP, sync file, etc.)
 */
class ILogger {
public:
    virtual ~ILogger() = default;

    /**
     * @brief Initialize the logger with given configuration
     * @param config Logging configuration parameters
     * @return true if initialization successful, false otherwise
     */
    virtual bool initialize(const LoggingConfig& config) = 0;

    /**
     * @brief Log individual task execution data
     * @param data Task execution data (arrival_time, completion_time, etc.)
     */
    virtual void logIndividual(const TaskData& data) = 0;

    /**
     * @brief Log middle task partial response time
     * @param data Middle task data with partial timing information
     */
    virtual void logMiddle(const MiddleTaskData& data) = 0;

    /**
     * @brief Log end-to-end latency data
     * @param data E2E data with cumulative chain information
     */
    virtual void logE2E(const E2EData& data) = 0;

    /**
     * @brief Flush any pending log data
     */
    virtual void flush() = 0;

    /**
     * @brief Check if logger is ready for operation
     * @return true if ready, false otherwise
     */
    virtual bool isReady() const = 0;

    /**
     * @brief Shutdown and cleanup logging resources
     */
    virtual void shutdown() = 0;
};