/**
 * Simple Chain Test: Detection (SOURCE) -> Planner (SINK)
 *
 * Tests AccumulatedChain propagation without FIFO scheduler.
 * Uses manual sleep to control execution order.
 */

#include "workloads/SourceWorkload.h"
#include "workloads/SinkWorkload.h"
#include "communicators/SHMCommunicator.h"
#include "core/TaskConfig.h"
#include "core/Utils.h"
#include <iostream>
#include <memory>
#include <thread>
#include <chrono>

TaskConfig createDetectionConfig() {
    TaskConfig config;
    config.name = "detection";
    config.type_str = "SOURCE";
    config.period_ms = 200;
    config.chain_ids = {5};
    config.communication.output_size = 768000;  // 750KB
    config.arch = Utils::getEnvironmentVariable("ARCH", "aadp");

    ExecutionPhase phase;
    phase.name = "test_phase";
    phase.type = "CPU";
    phase.ticks.push_back(ArchTicks("aadp", 1000000));
    phase.ticks.push_back(ArchTicks("x86", 1200000));
    config.runtime.execution_phases.push_back(phase);

    return config;
}

TaskConfig createPlannerConfig() {
    TaskConfig config;
    config.name = "planner";
    config.type_str = "SINK";
    config.period_ms = 15;
    config.chain_ids = {5};
    config.arch = Utils::getEnvironmentVariable("ARCH", "aadp");

    CommEndpoint input;
    input.source_task = "detection";
    input.size = 768000;
    config.communication.inputs.push_back(input);

    ExecutionPhase phase;
    phase.name = "test_phase";
    phase.type = "CPU";
    phase.ticks.push_back(ArchTicks("aadp", 500000));
    phase.ticks.push_back(ArchTicks("x86", 600000));
    config.runtime.execution_phases.push_back(phase);

    return config;
}

int main() {
    std::cout << "========================================" << std::endl;
    std::cout << "Simple Chain Test: Detection -> Planner" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "ARCH: " << Utils::getEnvironmentVariable("ARCH", "aadp") << std::endl;
    std::cout << std::endl;

    // ===== Setup Detection =====
    std::cout << "[Setup] Creating Detection task..." << std::endl;
    TaskConfig det_config = createDetectionConfig();
    auto det_workload = std::make_unique<SourceWorkload>();
    auto det_comm = std::make_shared<SHMCommunicator>();
    det_comm->setTaskName("detection");

    CommunicationConfig det_comm_config;
    det_comm_config.method = "SHM";
    det_comm_config.output_size = 768000;

    if (!det_comm->initialize(det_comm_config)) {
        std::cerr << "[Error] Failed to init detection communicator" << std::endl;
        return 1;
    }

    det_workload->setCommunicator(det_comm);
    if (!det_workload->initialize(det_config)) {
        std::cerr << "[Error] Failed to init detection workload" << std::endl;
        return 1;
    }
    std::cout << "[Setup] Detection ready" << std::endl;
    std::cout << std::endl;

    // ===== Setup Planner =====
    std::cout << "[Setup] Creating Planner task..." << std::endl;
    TaskConfig plan_config = createPlannerConfig();
    auto plan_workload = std::make_unique<SinkWorkload>();
    auto plan_comm = std::make_shared<SHMCommunicator>();
    plan_comm->setTaskName("planner");

    CommunicationConfig plan_comm_config;
    plan_comm_config.method = "SHM";
    plan_comm_config.inputs = plan_config.communication.inputs;

    if (!plan_comm->initialize(plan_comm_config)) {
        std::cerr << "[Error] Failed to init planner communicator" << std::endl;
        return 1;
    }

    plan_workload->setCommunicator(plan_comm);
    if (!plan_workload->initialize(plan_config)) {
        std::cerr << "[Error] Failed to init planner workload" << std::endl;
        return 1;
    }
    std::cout << "[Setup] Planner ready" << std::endl;
    std::cout << std::endl;

    // ===== Execute Test =====
    std::cout << "========================================" << std::endl;
    std::cout << "[Test] Executing Detection..." << std::endl;
    std::cout << "========================================" << std::endl;
    det_workload->execute();
    std::cout << std::endl;

    std::cout << "[Test] Sleeping 100ms for SHM sync..." << std::endl;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    std::cout << std::endl;

    std::cout << "========================================" << std::endl;
    std::cout << "[Test] Executing Planner..." << std::endl;
    std::cout << "========================================" << std::endl;
    plan_workload->execute();
    std::cout << std::endl;

    // ===== Cleanup =====
    std::cout << "========================================" << std::endl;
    std::cout << "[Cleanup] Shutting down..." << std::endl;
    det_workload->shutdown();
    plan_workload->shutdown();

    std::cout << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Test Complete!" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Expected: Planner should log E2E latency for chain 5" << std::endl;
    std::cout << std::endl;

    return 0;
}
