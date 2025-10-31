#include "workloads/SourceWorkload.h"
#include "communicators/SHMCommunicator.h"
#include "core/TaskConfig.h"
#include "core/Utils.h"
#include <iostream>
#include <memory>
#include <csignal>
#include <atomic>
#include <thread>
#include <chrono>

// Global flag for graceful shutdown
std::atomic<bool> g_running(true);

void signal_handler(int signal) {
    if (signal == SIGINT || signal == SIGTERM) {
        std::cout << "\n[Main] Received shutdown signal" << std::endl;
        g_running = false;
    }
}

// Helper function to manually load detection config (no YAML parser yet)
TaskConfig loadDetectionConfig() {
    TaskConfig config;

    // Task info
    config.name = "detection";
    config.id = Utils::calculateTaskId("detection");
    config.type_str = "SOURCE";
    config.period_ms = 200;
    config.chain_ids = {5};

    // Communication
    config.communication.method = "SHM";
    config.communication.output_size = 768000;  // 750KB

    // Runtime phases
    ExecutionPhase phase1;
    phase1.name = "preprocessing";
    phase1.type = "CPU";
    phase1.ticks.push_back(ArchTicks("x86", 6354526));

    ExecutionPhase phase2;
    phase2.name = "gpu_inference";
    phase2.type = "GPU";
    phase2.ticks.push_back(ArchTicks("x86", 174000000));

    ExecutionPhase phase3;
    phase3.name = "postprocessing";
    phase3.type = "CPU";
    phase3.ticks.push_back(ArchTicks("aadp", 1816000));
    phase3.ticks.push_back(ArchTicks("x86", 1816000));

    config.runtime.execution_phases.push_back(phase1);
    config.runtime.execution_phases.push_back(phase2);
    config.runtime.execution_phases.push_back(phase3);

    // Environment variables
    config.arch = Utils::getEnvironmentVariable("ARCH", "aadp");
    config.logger_ip = Utils::getEnvironmentVariable("LOGGER_IP", "127.0.0.1");
    config.logger_port = Utils::getEnvironmentVariableAsInt("LOGGER_PORT", 9999);
    config.sched_type = Utils::getEnvironmentVariable("SCHED_TYPE", "fifo");
    config.hyper_period_ms = Utils::getEnvironmentVariableAsInt("HYPER_PERIOD_MS", 6600);
    config.offset_for_phase_ms = Utils::getEnvironmentVariableAsDouble("OFFSET_FOR_PHASE_MS", 0.0);
    config.shm_base_path = Utils::getEnvironmentVariable("SHARED_MEMORY_PATH", "/dev/shm/waters2019");

    return config;
}

int main(int argc, char* argv[]) {
    std::cout << "=== TaskRunner - Detection Task Test ===" << std::endl;

    // Setup signal handlers
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    // Load configuration
    TaskConfig config = loadDetectionConfig();
    std::cout << "[Main] Loaded config: " << config.name
              << " (arch=" << config.arch << ", period=" << config.period_ms << "ms)" << std::endl;

    // Create workload
    auto workload = std::make_unique<SourceWorkload>();

    // Create and configure communicator
    auto communicator = std::make_shared<SHMCommunicator>();
    communicator->setTaskName(config.name);

    // Initialize communicator
    if (!communicator->initialize(config.communication)) {
        std::cerr << "[Main] Failed to initialize communicator" << std::endl;
        return 1;
    }

    // Set communicator in workload
    workload->setCommunicator(communicator);

    // Initialize workload
    if (!workload->initialize(config)) {
        std::cerr << "[Main] Failed to initialize workload" << std::endl;
        return 1;
    }

    std::cout << "[Main] Starting execution loop (press Ctrl+C to stop)" << std::endl;

    // Simple periodic execution loop
    int iteration = 0;
    const int max_iterations = 5;  // Run 5 iterations for testing

    while (g_running && iteration < max_iterations) {
        // Execute task
        workload->execute();

        // Sleep for period
        std::this_thread::sleep_for(std::chrono::milliseconds(config.period_ms));

        iteration++;
    }

    std::cout << "[Main] Shutting down..." << std::endl;

    // Cleanup
    workload->shutdown();
    communicator->shutdown();

    std::cout << "[Main] Completed " << iteration << " iterations" << std::endl;
    std::cout << "=== Test Complete ===" << std::endl;

    return 0;
}
