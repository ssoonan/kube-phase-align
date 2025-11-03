#include "workloads/SourceWorkload.h"
#include "workloads/MiddleWorkload.h"
#include "workloads/SinkWorkload.h"
#include "communicators/SHMCommunicator.h"
#include "core/TaskConfig.h"
#include <iostream>
#include <thread>
#include <vector>
#include <signal.h>
#include <memory>
#include <chrono>

/**
 * @brief Chain 1 Periodic Execution Test
 *
 * LiDAR Grabber (33ms) → Localization (400ms) → EKF (15ms) → Planner (15ms)
 *
 * Each task runs in its own thread with FIFOScheduler.
 * Tests real-time periodic execution and E2E latency measurement.
 */

// Global workloads for signal handler
std::shared_ptr<SourceWorkload> g_lidar;
std::shared_ptr<MiddleWorkload> g_localization;
std::shared_ptr<MiddleWorkload> g_ekf;
std::shared_ptr<SinkWorkload> g_planner;

void signalHandler(int signum) {
    std::cout << "\n[Signal] Caught signal " << signum << ", stopping all tasks..." << std::endl;
    if (g_lidar) g_lidar->stop();
    if (g_localization) g_localization->stop();
    if (g_ekf) g_ekf->stop();
    if (g_planner) g_planner->stop();
}

bool setupTask(const std::string& yaml_path, const std::string& task_name,
               TaskConfig& config, std::shared_ptr<SHMCommunicator>& comm) {
    std::cout << "[Setup] Loading " << yaml_path << "..." << std::endl;
    if (!config.loadFromFile(yaml_path)) {
        std::cerr << "[FAIL] Failed to load " << yaml_path << std::endl;
        return false;
    }

    comm = std::make_shared<SHMCommunicator>();
    comm->setTaskName(task_name);

    CommunicationConfig comm_config;
    comm_config.method = "SHM";
    comm_config.inputs = config.communication.inputs;
    comm_config.output_size = config.communication.output_size;

    if (!comm->initialize(comm_config)) {
        std::cerr << "[FAIL] Failed to initialize " << task_name << " communicator" << std::endl;
        return false;
    }

    std::cout << "[PASS] " << task_name << " configured (period="
              << config.period_ms << "ms)" << std::endl;
    return true;
}

int main() {
    std::cout << "========================================" << std::endl;
    std::cout << "Chain 1 Periodic Execution Test" << std::endl;
    std::cout << "LiDAR → Localization → EKF → Planner" << std::endl;
    std::cout << "========================================\n" << std::endl;

    // Check root privileges
    if (geteuid() != 0) {
        std::cout << "[WARNING] Not running as root - SCHED_FIFO may not work" << std::endl;
        std::cout << "[WARNING] Run with: sudo ./build/test-chain1-periodic\n" << std::endl;
    }

    // Setup all tasks
    TaskConfig lidar_config, loc_config, ekf_config, planner_config;
    std::shared_ptr<SHMCommunicator> lidar_comm, loc_comm, ekf_comm, planner_comm;

    if (!setupTask("config/tasks/lidar-grabber.yaml", "lidar-grabber", lidar_config, lidar_comm)) return 1;
    if (!setupTask("config/tasks/localization.yaml", "localization", loc_config, loc_comm)) return 1;
    if (!setupTask("config/tasks/ekf.yaml", "ekf", ekf_config, ekf_comm)) return 1;
    if (!setupTask("config/tasks/planner.yaml", "planner", planner_config, planner_comm)) return 1;

    std::cout << std::endl;

    // Create workloads
    std::cout << "[Setup] Creating workloads..." << std::endl;

    g_lidar = std::make_shared<SourceWorkload>();
    g_lidar->setCommunicator(lidar_comm);
    if (!g_lidar->initialize(lidar_config)) return 1;

    g_localization = std::make_shared<MiddleWorkload>();
    g_localization->setCommunicator(loc_comm);
    if (!g_localization->initialize(loc_config)) return 1;

    g_ekf = std::make_shared<MiddleWorkload>();
    g_ekf->setCommunicator(ekf_comm);
    if (!g_ekf->initialize(ekf_config)) return 1;

    g_planner = std::make_shared<SinkWorkload>();
    g_planner->setCommunicator(planner_comm);
    if (!g_planner->initialize(planner_config)) return 1;

    std::cout << "[PASS] All workloads created\n" << std::endl;

    // Setup signal handler
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);

    std::cout << "========================================" << std::endl;
    std::cout << "Starting Periodic Execution ( iterations each)" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Press Ctrl+C to stop early\n" << std::endl;

    // Launch threads for each task
    std::vector<std::thread> threads;

    threads.emplace_back([&]() {
        std::cout << "[Thread] LiDAR Grabber thread started" << std::endl;
        g_lidar->run();  //  iterations
    });

    threads.emplace_back([&]() {
        std::cout << "[Thread] Localization thread started" << std::endl;
        g_localization->run();
    });

    threads.emplace_back([&]() {
        std::cout << "[Thread] EKF thread started" << std::endl;
        g_ekf->run();
    });

    threads.emplace_back([&]() {
        std::cout << "[Thread] Planner thread started" << std::endl;
        g_planner->run();
    });

    std::cout << "\n[Main] All threads launched, waiting for completion..." << std::endl;

    // Wait for all threads
    for (auto& thread : threads) {
        thread.join();
    }

    std::cout << "\n========================================" << std::endl;
    std::cout << "Test Completed" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Expected behavior:" << std::endl;
    std::cout << "- All tasks align to 6600ms hyper-period" << std::endl;
    std::cout << "- LiDAR executes every 33ms" << std::endl;
    std::cout << "- Localization executes every 400ms" << std::endl;
    std::cout << "- EKF executes every 15ms" << std::endl;
    std::cout << "- Planner executes every 15ms and logs E2E latencies" << std::endl;
    std::cout << "- E2E latency includes full chain propagation delay" << std::endl;

    // Cleanup
    g_lidar->shutdown();
    g_localization->shutdown();
    g_ekf->shutdown();
    g_planner->shutdown();

    return 0;
}
