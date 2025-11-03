#include "core/TaskRunner.h"
#include "core/DebugLog.h"
#include "core/Utils.h"
#include <iostream>
#include <cstdlib>

/**
 * @file task_runner_main.cpp
 * @brief Main entry point for TaskRunner executable
 *
 * Usage:
 *   task-runner <config_path>
 *
 * Environment variables:
 *   - ARCH: Architecture name (default: aadp)
 *   - LOGGER_IP: Logger server IP (default: 127.0.0.1)
 *   - LOGGER_PORT: Logger server port (default: 9999)
 *   - LOG_BASE_PATH: Log directory (default: logs/)
 *   - OFFSET_FOR_PHASE_MS: Phase offset in ms (default: 0.0)
 *   - HYPER_PERIOD_MS: Hyper period in ms (default: 6600)
 *   - SCHED_TYPE: Scheduler type (default: fifo)
 *   - ENABLE_ASYNC_LOGGING: Enable UDP logging (default: 1)
 *   - SHARED_MEMORY_BASE_PATH: SHM base path (default: /dev/shm/waters2019)
 */

void printUsage(const char* program_name) {
    std::cerr << "Usage: " << program_name << " <config_path>\n\n";
    std::cerr << "Example:\n";
    std::cerr << "  " << program_name << " config/tasks/detection.yaml\n\n";
    std::cerr << "Environment Variables:\n";
    std::cerr << "  ARCH                     Architecture (aadp|x86|agx-orin|rpi4)\n";
    std::cerr << "  LOGGER_IP                Logger server IP\n";
    std::cerr << "  LOG_BASE_PATH            Log directory path\n";
    std::cerr << "  OFFSET_FOR_PHASE_MS      Phase offset in milliseconds\n";
    std::cerr << "  SCHED_TYPE               Scheduler type (fifo|deadline)\n";
    std::cerr << "  ENABLE_ASYNC_LOGGING     Enable UDP logging (0|1)\n";
}

int main(int argc, char* argv[]) {
    // Parse command line arguments
    if (argc < 2) {
        printUsage(argv[0]);
        return 1;
    }

    std::string config_path = argv[1];

    // Print banner
#ifdef BUILD_TYPE_DEBUG
    std::cout << "=== TaskRunner (DEBUG MODE) ===\n";
#else
    std::cout << "=== TaskRunner (PRODUCTION MODE) ===\n";
#endif
    std::cout << "Config: " << config_path << "\n";
    std::cout << "Architecture: " << Utils::getEnvironmentVariable("ARCH", "aadp") << "\n";
    std::cout << "Log Path: " << Utils::getEnvironmentVariable("LOG_BASE_PATH", "logs/") << "\n";
    std::cout << "\n";

    // Check if running as root (required for SCHED_FIFO)
    if (geteuid() != 0) {
        std::cerr << "[WARNING] Not running as root - SCHED_FIFO may not work\n";
        std::cerr << "[WARNING] Run with: sudo " << argv[0] << " " << config_path << "\n\n";
    }

    // Create and initialize TaskRunner
    TaskRunner runner;
    if (!runner.initialize(config_path)) {
        ERROR_LOG("Failed to initialize TaskRunner");
        return 1;
    }

    INFO_LOG("TaskRunner initialized, starting execution...");

    // Run task
    runner.run();

    INFO_LOG("TaskRunner execution completed");
    return 0;
}
