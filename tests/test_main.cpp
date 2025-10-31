#include <gtest/gtest.h>
#include <iostream>

int main(int argc, char** argv) {
    std::cout << "=== TaskRunner Test Suite ===" << std::endl;
    std::cout << "Testing Chain 1 Scenario: lidar -> localization -> ekf -> planner" << std::endl;
    std::cout << "Focus: Non-blocking communication, E2E latency, async logging" << std::endl;
    std::cout << std::endl;

    // Initialize Google Test
    ::testing::InitGoogleTest(&argc, argv);

    // Run tests
    int result = RUN_ALL_TESTS();

    std::cout << std::endl;
    if (result == 0) {
        std::cout << "=== All Tests Passed! ===" << std::endl;
    } else {
        std::cout << "=== Some Tests Failed ===" << std::endl;
    }

    return result;
}