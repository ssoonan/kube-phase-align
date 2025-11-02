#include "schedulers/FIFOScheduler.h"
#include "core/Utils.h"
#include <iostream>
#include <iomanip>
#include <unistd.h>

/**
 * @brief Simple test for FIFOScheduler
 *
 * Tests:
 * 1. Hyper-period alignment
 * 2. Periodic execution
 * 3. Cycle counter
 */

void printTime(const char* label) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    double time_ms = now.tv_sec * 1000.0 + now.tv_nsec / 1e6;
    std::cout << "[" << label << "] Time: " << std::fixed << std::setprecision(3)
              << time_ms << " ms" << std::endl;
}

int main() {
    std::cout << "========================================"  << std::endl;
    std::cout << "FIFOScheduler Test" << std::endl;
    std::cout << "========================================\n" << std::endl;

    // Check if running as root (needed for SCHED_FIFO)
    if (geteuid() != 0) {
        std::cout << "[WARNING] Not running as root - SCHED_FIFO may not work" << std::endl;
        std::cout << "[WARNING] Run with: sudo ./build/test-scheduler\n" << std::endl;
    }

    // Create scheduler with 100ms period
    FIFOScheduler scheduler;

    SchedulingConfig config;
    config.period_ms = 100;              // 100ms period
    config.priority = 99;                 // Highest RT priority
    config.offset_for_phase_ms = 50.0;   // 50ms phase offset
    config.hyper_period_ms = 6600;       // 6600ms hyper-period
    config.sched_type = "fifo";

    std::cout << "[Setup] Initializing scheduler..." << std::endl;
    std::cout << "  Period: " << config.period_ms << "ms" << std::endl;
    std::cout << "  Priority: " << config.priority << std::endl;
    std::cout << "  Phase offset: " << config.offset_for_phase_ms << "ms" << std::endl;
    std::cout << "  Hyper-period: " << config.hyper_period_ms << "ms\n" << std::endl;

    if (!scheduler.initialize(config)) {
        std::cerr << "[FAIL] Failed to initialize scheduler" << std::endl;
        return 1;
    }

    std::cout << "[PASS] Scheduler initialized\n" << std::endl;

    // Test periodic execution
    std::cout << "========================================" << std::endl;
    std::cout << "Running 5 periodic cycles" << std::endl;
    std::cout << "========================================\n" << std::endl;

    for (int i = 0; i < 5; i++) {
        std::cout << "--- Cycle " << i << " ---" << std::endl;
        printTime("Before wait");

        // Wait for next cycle
        if (!scheduler.waitNextCycle()) {
            std::cerr << "[FAIL] waitNextCycle failed" << std::endl;
            return 1;
        }

        printTime("After wait ");
        std::cout << "Cycle number: " << scheduler.getCurrentCycle() << std::endl;

        // Simulate some work
        usleep(10000);  // 10ms

        std::cout << std::endl;
    }

    std::cout << "========================================" << std::endl;
    std::cout << "Test PASSED" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Observations:" << std::endl;
    std::cout << "- First cycle should align to hyper-period boundary + offset" << std::endl;
    std::cout << "- Subsequent cycles should be exactly " << config.period_ms << "ms apart" << std::endl;
    std::cout << "- Cycle counter should increment: 0, 1, 2, 3, 4" << std::endl;

    return 0;
}
