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
 *   - OFFSET_FOR_PHASE_MS: Phase offset in ms (default: -1.0, immediate start)
 *   - HYPER_PERIOD_MS: Hyper period in ms (default: 6600)
 *   - SCHED_TYPE: Scheduler type (default: fifo)
 *   - ENABLE_ASYNC_LOGGING: Enable UDP logging (default: 1)
 *   - SHARED_MEMORY_PATH: SHM base path (default: /dev/shm/rtacc)
 */

void printUsage(const char* program_name) {
    DEBUG_LOG_CERR << "Usage: " << program_name << " <config_path>\n\n";
    DEBUG_LOG_CERR << "Example:\n";
    DEBUG_LOG_CERR << "  " << program_name << " benchmark/config/tasks/detection.yaml\n\n";
    DEBUG_LOG_CERR << "Environment Variables:\n";
    DEBUG_LOG_CERR << "  ARCH                     Architecture (aadp|x86|agx-orin|rpi4)\n";
    DEBUG_LOG_CERR << "  LOGGER_IP                Logger server IP\n";
    DEBUG_LOG_CERR << "  LOG_BASE_PATH            Log directory path\n";
    DEBUG_LOG_CERR << "  OFFSET_FOR_PHASE_MS      Phase offset in milliseconds\n";
    DEBUG_LOG_CERR << "  SCHED_TYPE               Scheduler type (fifo|deadline)\n";
    DEBUG_LOG_CERR << "  ENABLE_ASYNC_LOGGING     Enable UDP logging (0|1)\n";
}

// Global to store main start time for timing measurement
static struct timespec g_main_start_time;

int main(int argc, char* argv[]) {
    // Record main entry time
    Utils::getCurrentTime(g_main_start_time);

    // Parse command line arguments
    if (argc < 2) {
        printUsage(argv[0]);
        return 1;
    }

    std::string config_path = argv[1];

    // Print banner
#ifdef BUILD_TYPE_DEBUG
    DEBUG_LOG_COUT << "=== TaskRunner (DEBUG MODE) ===\n";
#else
    DEBUG_LOG_COUT << "=== TaskRunner (PRODUCTION MODE) ===\n";
#endif
    DEBUG_LOG_COUT << "Config: " << config_path << "\n";
    DEBUG_LOG_COUT << "Architecture: " << Utils::getEnvironmentVariable("ARCH", "aadp") << "\n";
    DEBUG_LOG_COUT << "Log Path: " << Utils::getEnvironmentVariable("LOG_BASE_PATH", "logs/") << "\n";
    DEBUG_LOG_COUT << "\n";

    // Check if running as root (required for SCHED_FIFO)
    if (geteuid() != 0) {
        DEBUG_LOG_CERR << "[WARNING] Not running as root - SCHED_FIFO may not work\n";
        DEBUG_LOG_CERR << "[WARNING] Run with: sudo " << argv[0] << " " << config_path << "\n\n";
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

// Helper function to get main start time (used by TaskRunner)
const struct timespec& getMainStartTime() {
    return g_main_start_time;
}
