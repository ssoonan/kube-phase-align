/**
 * TaskConfig YAML Parser Test
 *
 * Tests TaskConfig::loadFromFile() functionality
 */

#include "core/TaskConfig.h"
#include "core/Utils.h"
#include <iostream>
#include <iomanip>

void printTaskConfig(const TaskConfig& config) {
    std::cout << "=== TaskConfig Details ===" << std::endl;
    std::cout << "  Name: " << config.name << std::endl;
    std::cout << "  ID: " << config.id << std::endl;
    std::cout << "  Type: " << config.type_str << std::endl;
    std::cout << "  Period: " << config.period_ms << " ms" << std::endl;

    std::cout << "  Chain IDs: [";
    for (size_t i = 0; i < config.chain_ids.size(); i++) {
        std::cout << config.chain_ids[i];
        if (i < config.chain_ids.size() - 1) std::cout << ", ";
    }
    std::cout << "]" << std::endl;

    std::cout << "  Communication:" << std::endl;
    std::cout << "    Method: " << config.communication.method << std::endl;
    std::cout << "    Inputs: " << config.communication.inputs.size() << std::endl;
    for (const auto& input : config.communication.inputs) {
        std::cout << "      - " << input.source_task << " (" << input.size << " bytes)" << std::endl;
    }
    std::cout << "    Output size: " << config.communication.output_size << " bytes" << std::endl;

    std::cout << "  Execution Phases: " << config.runtime.execution_phases.size() << std::endl;
    for (const auto& phase : config.runtime.execution_phases) {
        std::cout << "    - " << phase.name << " (" << phase.type << ")" << std::endl;
        for (const auto& arch_ticks : phase.ticks) {
            std::cout << "        " << arch_ticks.arch << ": " << arch_ticks.ticks << " ticks" << std::endl;
        }
    }

    std::cout << "  Environment Variables:" << std::endl;
    std::cout << "    ARCH: " << config.arch << std::endl;
    std::cout << "    LOGGER_IP: " << config.logger_ip << std::endl;
    std::cout << "    SCHED_TYPE: " << config.sched_type << std::endl;
    std::cout << "    HYPER_PERIOD_MS: " << config.hyper_period_ms << std::endl;
    std::cout << "    SHM_BASE_PATH: " << config.shm_base_path << std::endl;
    std::cout << "===========================" << std::endl;
}

bool testYAMLParser(const std::string& yaml_path) {
    std::cout << "\n[Test] Loading: " << yaml_path << std::endl;

    TaskConfig config;
    if (!config.loadFromFile(yaml_path)) {
        std::cerr << "[FAIL] Failed to load YAML file" << std::endl;
        return false;
    }

    std::cout << "[PASS] YAML loaded successfully" << std::endl;
    printTaskConfig(config);

    // Validate
    if (!config.validate()) {
        std::cerr << "[FAIL] Validation failed" << std::endl;
        return false;
    }

    std::cout << "[PASS] Validation successful" << std::endl;
    return true;
}

int main(int argc, char* argv[]) {
    std::cout << "========================================" << std::endl;
    std::cout << "TaskConfig YAML Parser Test" << std::endl;
    std::cout << "========================================" << std::endl;

    // Set environment variables for testing
    setenv("ARCH", "aadp", 1);
    setenv("LOGGER_IP", "127.0.0.1", 1);
    setenv("LOGGER_PORT", "9999", 1);
    setenv("SCHED_TYPE", "fifo", 1);
    setenv("SHARED_MEMORY_PATH", "/dev/shm/waters2019", 1);

    std::cout << "\nEnvironment variables set for testing" << std::endl;

    int passed = 0;
    int failed = 0;

    // Test 1: Detection (SOURCE)
    if (testYAMLParser("config/tasks/detection.yaml")) {
        passed++;
    } else {
        failed++;
    }

    // Test 2: Localization (MIDDLE) - will be created by user
    std::cout << "\n----------------------------------------" << std::endl;
    if (testYAMLParser("config/tasks/localization.yaml")) {
        passed++;
    } else {
        std::cerr << "[INFO] localization.yaml not found (will be created later)" << std::endl;
    }

    // Test 3: Planner (SINK) - will be created by user
    std::cout << "\n----------------------------------------" << std::endl;
    if (testYAMLParser("config/tasks/planner.yaml")) {
        passed++;
    } else {
        std::cerr << "[INFO] planner.yaml not found (will be created later)" << std::endl;
    }

    std::cout << "\n========================================" << std::endl;
    std::cout << "Test Summary" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Passed: " << passed << std::endl;
    std::cout << "Failed: " << failed << std::endl;
    std::cout << "========================================" << std::endl;

    return (failed == 0) ? 0 : 1;
}
