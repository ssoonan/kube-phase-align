#pragma once

#include <memory>
#include <string>
#include <atomic>
#include <csignal>
#include "interfaces/IScheduler.h"
#include "interfaces/IWorkload.h"
#include "interfaces/ICommunicator.h"
#include "interfaces/ILogger.h"
#include "TaskConfig.h"

/**
 * @brief Main task execution engine
 *
 * Orchestrates the execution of a single task using configured components
 */
class TaskRunner {
private:
    // Core components
    std::unique_ptr<IScheduler> scheduler_;
    std::unique_ptr<IWorkload> workload_;
    std::unique_ptr<ICommunicator> communicator_;
    std::unique_ptr<ILogger> logger_;

    // Configuration
    TaskConfig task_config_;
    GlobalConfig global_config_;

    // Runtime state
    std::atomic<bool> running_;
    std::atomic<bool> shutdown_requested_;
    uint64_t current_cycle_;

    // Signal handling
    static std::atomic<bool> signal_received_;
    static void signalHandler(int signal);

public:
    TaskRunner();
    ~TaskRunner();

    /**
     * @brief Initialize TaskRunner with configuration
     * @param task_config_path Path to task-specific YAML configuration
     * @param global_config_path Path to global JSON configuration (optional)
     * @return true if initialization successful
     */
    bool initialize(const std::string& task_config_path,
                   const std::string& global_config_path = "");

    /**
     * @brief Initialize TaskRunner from environment variables
     *
     * Reads configuration paths from:
     * - TASK_CONFIG_PATH or CONFIG_PATH
     * - GLOBAL_CONFIG_PATH
     * - TASK_TYPE (for default configuration)
     *
     * @return true if initialization successful
     */
    bool initializeFromEnvironment();

    /**
     * @brief Run the main task execution loop
     *
     * This method implements the core real-time task execution loop:
     * 1. Wait for next cycle (scheduler)
     * 2. Execute workload
     * 3. Handle communication and logging
     * 4. Repeat until shutdown
     */
    void run();

    /**
     * @brief Request graceful shutdown
     */
    void requestShutdown();

    /**
     * @brief Check if task is currently running
     * @return true if running, false if stopped
     */
    bool isRunning() const { return running_.load(); }

    /**
     * @brief Get current execution cycle number
     * @return Current cycle count
     */
    uint64_t getCurrentCycle() const { return current_cycle_; }

    /**
     * @brief Get task configuration
     * @return Reference to task configuration
     */
    const TaskConfig& getTaskConfig() const { return task_config_; }

    /**
     * @brief Get global configuration
     * @return Reference to global configuration
     */
    const GlobalConfig& getGlobalConfig() const { return global_config_; }

private:
    /**
     * @brief Shutdown and cleanup all resources
     */
    void shutdown();

    /**
     * @brief Setup signal handlers for graceful shutdown
     */
    void setupSignalHandlers();

    /**
     * @brief Validate configuration consistency
     * @return true if configuration is valid
     */
    bool validateConfiguration();

    /**
     * @brief Apply environment variable overrides
     */
    void applyEnvironmentOverrides();

    /**
     * @brief Get phase offset from environment or configuration
     * @return Phase offset in milliseconds
     */
    double getPhaseOffset() const;
};