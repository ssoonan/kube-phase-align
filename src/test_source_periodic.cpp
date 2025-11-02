#include "workloads/SourceWorkload.h"
#include "communicators/SHMCommunicator.h"
#include "core/TaskConfig.h"
#include <iostream>
#include <signal.h>
#include <memory>

/**
 * @brief Test SourceWorkload periodic execution with FIFOScheduler
 *
 * Tests:
 * 1. Periodic execution with scheduler
 * 2. Hyper-period alignment
 * 3. Data generation and transmission
 * 4. Graceful shutdown with SIGINT
 */

// Global pointer for signal handler
std::shared_ptr<SourceWorkload> g_workload;

void signalHandler(int signum) {
    std::cout << "\n[Signal] Caught signal " << signum << ", stopping..." << std::endl;
    if (g_workload) {
        g_workload->stop();
    }
}

int main() {
    std::cout << "========================================" << std::endl;
    std::cout << "SourceWorkload Periodic Execution Test" << std::endl;
    std::cout << "========================================\n" << std::endl;

    // Check root privileges
    if (geteuid() != 0) {
        std::cout << "[WARNING] Not running as root - SCHED_FIFO may not work" << std::endl;
        std::cout << "[WARNING] Run with: sudo ./build/test-source-periodic\n" << std::endl;
    }

    // Load detection task configuration
    TaskConfig config;
    std::cout << "[Setup] Loading detection.yaml..." << std::endl;
    if (!config.loadFromFile("config/tasks/detection.yaml")) {
        std::cerr << "[FAIL] Failed to load detection.yaml" << std::endl;
        return 1;
    }
    std::cout << "[PASS] Configuration loaded" << std::endl;
    std::cout << "  Task: " << config.name << std::endl;
    std::cout << "  Period: " << config.period_ms << "ms" << std::endl;
    std::cout << "  Chain: " << config.chain_ids[0] << std::endl;
    std::cout << "  Output size: " << config.communication.output_size << " bytes\n" << std::endl;

    // Create workload
    std::cout << "[Setup] Creating SourceWorkload..." << std::endl;
    g_workload = std::make_shared<SourceWorkload>();

    // Create communicator
    auto communicator = std::make_shared<SHMCommunicator>();
    communicator->setTaskName("detection");

    CommunicationConfig comm_config;
    comm_config.method = "SHM";
    comm_config.output_size = config.communication.output_size;

    if (!communicator->initialize(comm_config)) {
        std::cerr << "[FAIL] Failed to initialize communicator" << std::endl;
        return 1;
    }

    g_workload->setCommunicator(communicator);

    if (!g_workload->initialize(config)) {
        std::cerr << "[FAIL] Failed to initialize workload" << std::endl;
        return 1;
    }
    std::cout << "[PASS] SourceWorkload initialized\n" << std::endl;

    // Setup signal handler for graceful shutdown
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);

    std::cout << "========================================" << std::endl;
    std::cout << "Starting Periodic Execution" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Press Ctrl+C to stop\n" << std::endl;

    // Run periodic execution (5 iterations for testing)
    g_workload->run(5);

    std::cout << "\n========================================" << std::endl;
    std::cout << "Test Completed" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Observations:" << std::endl;
    std::cout << "- First execution should align to hyper-period (6600ms)" << std::endl;
    std::cout << "- Subsequent executions should be " << config.period_ms << "ms apart" << std::endl;
    std::cout << "- Each execution should produce output data" << std::endl;
    std::cout << "- Task sequence should increment: 0, 1, 2, 3, 4" << std::endl;

    // Cleanup
    g_workload->shutdown();

    return 0;
}
