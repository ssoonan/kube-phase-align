#include "core/TaskFactory.h"
#include "core/DebugLog.h"
#include "schedulers/FIFOScheduler.h"
#include "workloads/SourceWorkload.h"
#include "workloads/MiddleWorkload.h"
#include "workloads/SinkWorkload.h"
#include "communicators/SHMCommunicator.h"
#include "loggers/AsyncLogger.h"
#include <mutex>

// Static member initialization
std::map<std::string, TaskFactory::SchedulerCreator> TaskFactory::scheduler_registry_;
std::map<std::string, TaskFactory::WorkloadCreator> TaskFactory::workload_registry_;
std::map<std::string, TaskFactory::CommunicatorCreator> TaskFactory::communicator_registry_;
std::map<std::string, TaskFactory::LoggerCreator> TaskFactory::logger_registry_;
std::once_flag TaskFactory::init_flag_;

std::unique_ptr<IScheduler> TaskFactory::createScheduler(const SchedulingConfig& config) {
    std::call_once(init_flag_, initializeDefaults);

    std::string sched_type = config.sched_type;
    if (sched_type.empty()) {
        sched_type = "fifo";  // Default
    }

    auto it = scheduler_registry_.find(sched_type);
    if (it != scheduler_registry_.end()) {
        DEBUG_LOG("Creating scheduler: %s", sched_type.c_str());
        return it->second(config);
    }

    ERROR_LOG("Unknown scheduler type: %s", sched_type.c_str());
    return nullptr;
}

std::unique_ptr<IWorkload> TaskFactory::createWorkload(const TaskConfig& config) {
    std::call_once(init_flag_, initializeDefaults);

    std::string type_str = config.type_str;

    auto it = workload_registry_.find(type_str);
    if (it != workload_registry_.end()) {
        DEBUG_LOG("Creating workload: %s", type_str.c_str());
        return it->second(config);
    }

    ERROR_LOG("Unknown workload type: %s", type_str.c_str());
    return nullptr;
}

std::shared_ptr<ICommunicator> TaskFactory::createCommunicator(const CommunicationConfig& config) {
    std::call_once(init_flag_, initializeDefaults);

    std::string method = config.method;
    if (method.empty()) {
        method = "SHM";  // Default
    }

    auto it = communicator_registry_.find(method);
    if (it != communicator_registry_.end()) {
        DEBUG_LOG("Creating communicator: %s", method.c_str());
        return it->second(config);
    }

    ERROR_LOG("Unknown communicator type: %s", method.c_str());
    return nullptr;
}

std::shared_ptr<ILogger> TaskFactory::createLogger(const LoggingConfig& config) {
    std::call_once(init_flag_, initializeDefaults);

    std::string logger_type = "async";  // Currently only async logger

    auto it = logger_registry_.find(logger_type);
    if (it != logger_registry_.end()) {
        DEBUG_LOG("Creating logger: %s", logger_type.c_str());
        return it->second(config);
    }

    ERROR_LOG("Unknown logger type: %s", logger_type.c_str());
    return nullptr;
}

void TaskFactory::registerScheduler(const std::string& policy_name, SchedulerCreator creator) {
    scheduler_registry_[policy_name] = creator;
    DEBUG_LOG("Registered scheduler: %s", policy_name.c_str());
}

void TaskFactory::registerWorkload(const std::string& workload_type, WorkloadCreator creator) {
    workload_registry_[workload_type] = creator;
    DEBUG_LOG("Registered workload: %s", workload_type.c_str());
}

void TaskFactory::registerCommunicator(const std::string& protocol_name, CommunicatorCreator creator) {
    communicator_registry_[protocol_name] = creator;
    DEBUG_LOG("Registered communicator: %s", protocol_name.c_str());
}

void TaskFactory::registerLogger(const std::string& logger_type, LoggerCreator creator) {
    logger_registry_[logger_type] = creator;
    DEBUG_LOG("Registered logger: %s", logger_type.c_str());
}

void TaskFactory::initializeDefaults() {
    // Register default schedulers
    registerScheduler("fifo", [](const SchedulingConfig& config) -> std::unique_ptr<IScheduler> {
        auto scheduler = std::make_unique<FIFOScheduler>();
        if (!scheduler->initialize(config)) {
            return nullptr;
        }
        return scheduler;
    });

    // Register default workloads
    registerWorkload("SOURCE", [](const TaskConfig& config) -> std::unique_ptr<IWorkload> {
        return std::make_unique<SourceWorkload>();
    });

    registerWorkload("MIDDLE", [](const TaskConfig& config) -> std::unique_ptr<IWorkload> {
        return std::make_unique<MiddleWorkload>();
    });

    registerWorkload("SINK", [](const TaskConfig& config) -> std::unique_ptr<IWorkload> {
        return std::make_unique<SinkWorkload>();
    });

    // Register default communicators
    registerCommunicator("SHM", [](const CommunicationConfig& config) -> std::shared_ptr<ICommunicator> {
        return std::make_unique<SHMCommunicator>();
    });

    // Register default loggers
    registerLogger("async", [](const LoggingConfig& config) -> std::shared_ptr<ILogger> {
        auto logger = std::make_unique<AsyncLogger>();
        if (!logger->initialize(config)) {
            return nullptr;
        }
        return logger;
    });

    INFO_LOG("TaskFactory defaults initialized");
}
