#pragma once

#include <memory>
#include <string>
#include <functional>
#include <map>
#include <mutex>
#include "interfaces/IScheduler.h"
#include "interfaces/IWorkload.h"
#include "interfaces/ICommunicator.h"
#include "interfaces/ILogger.h"
#include "TaskConfig.h"

/**
 * @brief Factory class for creating task components based on configuration
 *
 * Uses the Factory pattern to create appropriate implementations
 * based on configuration parameters
 */
class TaskFactory {
public:
    /**
     * @brief Create scheduler instance based on configuration
     * @param config Scheduling configuration
     * @return Unique pointer to scheduler instance
     */
    static std::unique_ptr<IScheduler> createScheduler(const SchedulingConfig& config);

    /**
     * @brief Create workload instance based on task configuration
     * @param config Complete task configuration
     * @return Unique pointer to workload instance
     */
    static std::unique_ptr<IWorkload> createWorkload(const TaskConfig& config);

    /**
     * @brief Create communicator instance based on configuration
     * @param config Communication configuration
     * @return Unique pointer to communicator instance
     */
    static std::shared_ptr<ICommunicator> createCommunicator(const CommunicationConfig& config);

    /**
     * @brief Create logger instance based on configuration
     * @param config Logging configuration
     * @return Unique pointer to logger instance
     */
    static std::shared_ptr<ILogger> createLogger(const LoggingConfig& config);

    /**
     * @brief Register custom scheduler implementation
     * @param policy_name Policy name for factory lookup
     * @param creator Function to create scheduler instance
     */
    using SchedulerCreator = std::function<std::unique_ptr<IScheduler>(const SchedulingConfig&)>;
    static void registerScheduler(const std::string& policy_name, SchedulerCreator creator);

    /**
     * @brief Register custom workload implementation
     * @param workload_type Workload type for factory lookup
     * @param creator Function to create workload instance
     */
    using WorkloadCreator = std::function<std::unique_ptr<IWorkload>(const TaskConfig&)>;
    static void registerWorkload(const std::string& workload_type, WorkloadCreator creator);

    /**
     * @brief Register custom communicator implementation
     * @param protocol_name Protocol name for factory lookup
     * @param creator Function to create communicator instance
     */
    using CommunicatorCreator = std::function<std::shared_ptr<ICommunicator>(const CommunicationConfig&)>;
    static void registerCommunicator(const std::string& protocol_name, CommunicatorCreator creator);

    /**
     * @brief Register custom logger implementation
     * @param logger_type Logger type for factory lookup
     * @param creator Function to create logger instance
     */
    using LoggerCreator = std::function<std::shared_ptr<ILogger>(const LoggingConfig&)>;
    static void registerLogger(const std::string& logger_type, LoggerCreator creator);

private:
    // Private constructor - static factory only
    TaskFactory() = default;

    // Static registry maps
    static std::map<std::string, SchedulerCreator> scheduler_registry_;
    static std::map<std::string, WorkloadCreator> workload_registry_;
    static std::map<std::string, CommunicatorCreator> communicator_registry_;
    static std::map<std::string, LoggerCreator> logger_registry_;

    // Initialize default implementations
    static void initializeDefaults();
    static std::once_flag init_flag_;
};