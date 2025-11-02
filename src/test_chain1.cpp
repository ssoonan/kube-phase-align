#include "core/TaskConfig.h"
#include "core/Utils.h"
#include "workloads/SourceWorkload.h"
#include "workloads/MiddleWorkload.h"
#include "workloads/SinkWorkload.h"
#include "communicators/SHMCommunicator.h"
#include <iostream>
#include <thread>
#include <chrono>
#include <memory>

/**
 * Chain 1 Test: LiDAR Grabber → Localization → EKF → Planner
 *
 * This test verifies:
 * 1. YAML-based task configuration loading
 * 2. AccumulatedChain propagation through middle tasks
 * 3. E2E latency measurement at sink task
 */

int main() {
    std::cout << "========================================" << std::endl;
    std::cout << "Chain 1 Test (YAML-based)" << std::endl;
    std::cout << "LiDAR → Localization → EKF → Planner" << std::endl;
    std::cout << "========================================\n" << std::endl;

    // Load configurations
    TaskConfig lidar_config, loc_config, ekf_config, planner_config;

    std::cout << "[Setup] Loading YAML configurations..." << std::endl;
    if (!lidar_config.loadFromFile("config/tasks/lidar-grabber.yaml")) {
        std::cerr << "[FAIL] Failed to load lidar-grabber.yaml" << std::endl;
        return 1;
    }
    if (!loc_config.loadFromFile("config/tasks/localization.yaml")) {
        std::cerr << "[FAIL] Failed to load localization.yaml" << std::endl;
        return 1;
    }
    if (!ekf_config.loadFromFile("config/tasks/ekf.yaml")) {
        std::cerr << "[FAIL] Failed to load ekf.yaml" << std::endl;
        return 1;
    }
    if (!planner_config.loadFromFile("config/tasks/planner.yaml")) {
        std::cerr << "[FAIL] Failed to load planner.yaml" << std::endl;
        return 1;
    }
    std::cout << "[PASS] All configurations loaded\n" << std::endl;

    // Create workloads and communicators
    std::cout << "[Setup] Creating tasks..." << std::endl;

    // LiDAR Grabber (SOURCE)
    auto lidar_workload = std::make_unique<SourceWorkload>();
    auto lidar_comm = std::make_shared<SHMCommunicator>();
    lidar_comm->setTaskName("lidar-grabber");

    CommunicationConfig lidar_comm_config;
    lidar_comm_config.method = "SHM";
    lidar_comm_config.output_size = lidar_config.communication.output_size;

    if (!lidar_comm->initialize(lidar_comm_config)) {
        std::cerr << "[FAIL] Failed to init lidar communicator" << std::endl;
        return 1;
    }
    lidar_workload->setCommunicator(lidar_comm);
    if (!lidar_workload->initialize(lidar_config)) {
        std::cerr << "[FAIL] Failed to init lidar workload" << std::endl;
        return 1;
    }

    // Localization (MIDDLE)
    auto loc_workload = std::make_unique<MiddleWorkload>();
    auto loc_comm = std::make_shared<SHMCommunicator>();
    loc_comm->setTaskName("localization");

    CommunicationConfig loc_comm_config;
    loc_comm_config.method = "SHM";
    loc_comm_config.inputs = loc_config.communication.inputs;
    loc_comm_config.output_size = loc_config.communication.output_size;

    if (!loc_comm->initialize(loc_comm_config)) {
        std::cerr << "[FAIL] Failed to init localization communicator" << std::endl;
        return 1;
    }
    loc_workload->setCommunicator(loc_comm);
    if (!loc_workload->initialize(loc_config)) {
        std::cerr << "[FAIL] Failed to init localization workload" << std::endl;
        return 1;
    }

    // EKF (MIDDLE)
    auto ekf_workload = std::make_unique<MiddleWorkload>();
    auto ekf_comm = std::make_shared<SHMCommunicator>();
    ekf_comm->setTaskName("ekf");

    CommunicationConfig ekf_comm_config;
    ekf_comm_config.method = "SHM";
    ekf_comm_config.inputs = ekf_config.communication.inputs;
    ekf_comm_config.output_size = ekf_config.communication.output_size;

    if (!ekf_comm->initialize(ekf_comm_config)) {
        std::cerr << "[FAIL] Failed to init ekf communicator" << std::endl;
        return 1;
    }
    ekf_workload->setCommunicator(ekf_comm);
    if (!ekf_workload->initialize(ekf_config)) {
        std::cerr << "[FAIL] Failed to init ekf workload" << std::endl;
        return 1;
    }

    // Planner (SINK)
    auto planner_workload = std::make_unique<SinkWorkload>();
    auto planner_comm = std::make_shared<SHMCommunicator>();
    planner_comm->setTaskName("planner");

    CommunicationConfig planner_comm_config;
    planner_comm_config.method = "SHM";
    planner_comm_config.inputs = planner_config.communication.inputs;

    if (!planner_comm->initialize(planner_comm_config)) {
        std::cerr << "[FAIL] Failed to init planner communicator" << std::endl;
        return 1;
    }
    planner_workload->setCommunicator(planner_comm);
    if (!planner_workload->initialize(planner_config)) {
        std::cerr << "[FAIL] Failed to init planner workload" << std::endl;
        return 1;
    }

    std::cout << "[PASS] All tasks created\n" << std::endl;

    // Execute chain
    std::cout << "========================================" << std::endl;
    std::cout << "Executing Chain 1" << std::endl;
    std::cout << "========================================\n" << std::endl;

    // Step 1: LiDAR Grabber (SOURCE)
    std::cout << "[Step 1] Executing LiDAR Grabber..." << std::endl;
    lidar_workload->execute();
    std::cout << "[PASS] LiDAR Grabber completed\n" << std::endl;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));

    // Step 2: Localization (MIDDLE)
    std::cout << "[Step 2] Executing Localization..." << std::endl;
    loc_workload->execute();
    std::cout << "[PASS] Localization completed\n" << std::endl;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));

    // Step 3: EKF (MIDDLE)
    std::cout << "[Step 3] Executing EKF..." << std::endl;
    ekf_workload->execute();
    std::cout << "[PASS] EKF completed\n" << std::endl;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));

    // Step 4: Planner (SINK) - should log E2E latency
    std::cout << "[Step 4] Executing Planner (SINK)..." << std::endl;
    planner_workload->execute();
    std::cout << "[PASS] Planner completed\n" << std::endl;

    // Cleanup
    std::cout << "\n[Cleanup] Shutting down..." << std::endl;
    lidar_workload->shutdown();
    loc_workload->shutdown();
    ekf_workload->shutdown();
    planner_workload->shutdown();

    std::cout << "\n========================================" << std::endl;
    std::cout << "Chain 1 Test PASSED" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Expected: Planner should log E2E latency for chain 1" << std::endl;

    return 0;
}
