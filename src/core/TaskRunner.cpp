#include "core/TaskRunner.h"
#include "core/TaskFactory.h"
#include "core/DebugLog.h"
#include "core/Utils.h"
#include "communicators/SHMCommunicator.h"
#include <csignal>
#include <cstring>
#include <cstdlib>

// Static member initialization
std::atomic<bool> TaskRunner::signal_received_(false);

TaskRunner::TaskRunner()
    : running_(false),
      shutdown_requested_(false),
      current_cycle_(0) {
}

TaskRunner::~TaskRunner() {
    shutdown();
}

bool TaskRunner::initialize(const std::string& task_config_path) {
    INFO_LOG("Initializing TaskRunner with config: %s", task_config_path.c_str());

    // 1. Load task configuration (fast operation)
    if (!task_config_.loadFromFile(task_config_path)) {
        ERROR_LOG("Failed to load task configuration: %s", task_config_path.c_str());
        return false;
    }

    INFO_LOG("Loaded task: %s (type=%s, period=%dms)",
            task_config_.name.c_str(),
            task_config_.type_str.c_str(),
            task_config_.period_ms);

    // 2. Apply environment variable overrides (fast operation)
    applyEnvironmentOverrides();

    // 3. Validate configuration (fast operation)
    if (!validateConfiguration()) {
        ERROR_LOG("Configuration validation failed");
        return false;
    }

    // 4. Create and initialize SCHEDULER ONLY (SCHED_FIFO setup)
    SchedulingConfig sched_config;
    sched_config.task_name = task_config_.name;
    sched_config.period_ms = task_config_.period_ms;
    sched_config.priority = 99;  // SCHED_FIFO priority
    sched_config.offset_for_phase_ms = getPhaseOffset();
    sched_config.hyper_period_ms = Utils::getEnvironmentVariableAsInt("HYPER_PERIOD_MS", 6600);
    sched_config.sched_type = Utils::getEnvironmentVariable("SCHED_TYPE", "fifo");

    scheduler_ = TaskFactory::createScheduler(sched_config);
    if (!scheduler_) {
        ERROR_LOG("Failed to create scheduler");
        return false;
    }

    // 5. Setup signal handlers (fast operation)
    setupSignalHandlers();

    INFO_LOG("TaskRunner initialized (deferred init enabled - communicator/logger/workload will be initialized in first job)");
    return true;
}

void TaskRunner::run() {
    INFO_LOG("Starting task execution loop: %s", task_config_.name.c_str());
    running_ = true;
    current_cycle_ = 0;
    bool first_cycle = true;

    // ===== Pre-loop: Create minimal workload for arrival time recording =====
    // Create workload with minimal initialization (only for calculateArrivalTime)
    workload_ = TaskFactory::createWorkload(task_config_);
    if (!workload_) {
        ERROR_LOG("Failed to create workload");
        return;
    }

    // Initialize workload with minimal config (no communicator/logger yet)
    if (!workload_->initialize(task_config_)) {
        ERROR_LOG("Failed to initialize workload");
        return;
    }

    while (!shutdown_requested_ && !signal_received_) {
        // Wait for next cycle (first cycle returns immediately without sleep)
        uint64_t arrival_time_us = scheduler_->waitNextCycle();
        if (arrival_time_us == 0) {
            WARN_LOG("Scheduler wait failed, exiting");
            break;
        }

        current_cycle_++;

        // ===== First cycle: Deferred initialization =====
        if (first_cycle) {
            INFO_LOG("First job: performing deferred initialization");

            // 1. Create and initialize communicator
            communicator_ = TaskFactory::createCommunicator(task_config_.communication);
            if (!communicator_) {
                ERROR_LOG("Failed to create communicator");
                break;
            }

            auto shm_comm = dynamic_cast<SHMCommunicator*>(communicator_.get());
            if (shm_comm) {
                shm_comm->setTaskName(task_config_.name);
            }

            if (!communicator_->initialize(task_config_.communication)) {
                ERROR_LOG("Failed to initialize communicator");
                break;
            }

            // 2. Create logger
            LoggingConfig log_config;
            log_config.task_name = task_config_.name;
            log_config.logger_ip = Utils::getEnvironmentVariable("LOGGER_IP", "127.0.0.1");
            log_config.logger_port = Utils::getEnvironmentVariableAsInt("LOGGER_PORT", 9999);
            log_config.log_base_path = Utils::getEnvironmentVariable("LOG_BASE_PATH", "logs/");
            log_config.enable_async = Utils::getEnvironmentVariableAsInt("ENABLE_ASYNC_LOGGING", 1) != 0;

            logger_ = TaskFactory::createLogger(log_config);
            if (!logger_) {
                ERROR_LOG("Failed to create logger");
                break;
            }

            // 3. Set communicator and logger to workload
            workload_->setCommunicator(communicator_);
            workload_->setLogger(logger_);

            INFO_LOG("Deferred initialization completed successfully");
            first_cycle = false;
        }
        // ===== End of first cycle initialization =====

        // Get actual current time for arrival (to properly reflect phase alignment)
        // Note: Phase system applies alignment from 2nd job onwards, so we need
        // the actual wakeup time, not the calculated time based on first job
        struct timespec actual_arrival;
        clock_gettime(CLOCK_MONOTONIC, &actual_arrival);
        uint64_t actual_arrival_time_us = static_cast<uint64_t>(actual_arrival.tv_sec) * 1000000ULL +
                                          static_cast<uint64_t>(actual_arrival.tv_nsec) / 1000ULL;

        // Execute workload with actual arrival time (not scheduler's calculated time)
        try {
            workload_->execute(actual_arrival_time_us);
        } catch (const std::exception& e) {
            ERROR_LOG("Workload execution failed: %s", e.what());
            // Continue execution despite error
        }

        // Check for shutdown request
        if (shutdown_requested_) {
            INFO_LOG("Shutdown requested, exiting loop");
            break;
        }
    }

    running_ = false;
    INFO_LOG("Task execution loop ended after %lu cycles", current_cycle_);
}

void TaskRunner::requestShutdown() {
    INFO_LOG("Shutdown requested");
    shutdown_requested_ = true;
}

void TaskRunner::shutdown() {
    if (workload_) {
        DEBUG_LOG("Shutting down workload");
        workload_->shutdown();
    }

    if (communicator_) {
        DEBUG_LOG("Shutting down communicator");
        communicator_->shutdown();
    }

    if (logger_) {
        DEBUG_LOG("Shutting down logger");
        logger_->shutdown();
    }

    running_ = false;
    DEBUG_LOG("TaskRunner shutdown complete");
}

void TaskRunner::setupSignalHandlers() {
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);
    DEBUG_LOG("Signal handlers installed");
}

void TaskRunner::signalHandler(int signal) {
    INFO_LOG("Received signal: %d", signal);
    signal_received_ = true;
}

bool TaskRunner::validateConfiguration() {
    // Check required fields
    if (task_config_.name.empty()) {
        ERROR_LOG("Task name is empty");
        return false;
    }

    if (task_config_.period_ms <= 0) {
        ERROR_LOG("Invalid period: %d ms", task_config_.period_ms);
        return false;
    }

    if (task_config_.chain_ids.empty()) {
        WARN_LOG("No chain IDs specified");
    }

    return true;
}

void TaskRunner::applyEnvironmentOverrides() {
    // Override offset_for_phase_ms from environment
    const char* offset_env = std::getenv("OFFSET_FOR_PHASE_MS");
    if (offset_env) {
        task_config_.offset_for_phase_ms = std::atof(offset_env);
        DEBUG_LOG("Override offset_for_phase_ms: %.2f ms", task_config_.offset_for_phase_ms);
    }

    // Override hyper_period_ms from environment
    const char* hyper_env = std::getenv("HYPER_PERIOD_MS");
    if (hyper_env) {
        task_config_.hyper_period_ms = std::atoi(hyper_env);
        DEBUG_LOG("Override hyper_period_ms: %d ms", task_config_.hyper_period_ms);
    }

    // Override sched_type from environment
    const char* sched_env = std::getenv("SCHED_TYPE");
    if (sched_env) {
        task_config_.sched_type = sched_env;
        DEBUG_LOG("Override sched_type: %s", task_config_.sched_type.c_str());
    }
}

double TaskRunner::getPhaseOffset() const {
    // Priority: environment variable > task config > default (0.0)
    const char* offset_env = std::getenv("OFFSET_FOR_PHASE_MS");
    if (offset_env) {
        return std::atof(offset_env);
    }

    return task_config_.offset_for_phase_ms;
}
