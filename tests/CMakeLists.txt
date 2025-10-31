cmake_minimum_required(VERSION 3.16)

# Find Google Test
find_package(GTest REQUIRED)
find_package(Threads REQUIRED)

# Include directories
include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/../src
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/interfaces
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/core
)

# Test source files
set(TEST_SOURCES
    test_main.cpp
    test_task_header.cpp
    test_udp_communication.cpp
    test_async_logging.cpp
    test_chain_scenario.cpp
)

# Mock implementations for testing
set(MOCK_SOURCES
    mocks/MockScheduler.cpp
    mocks/MockCommunicator.cpp
    mocks/MockLogger.cpp
    utils/TestUtils.cpp
)

# Create test executable
add_executable(task_runner_tests
    ${TEST_SOURCES}
    ${MOCK_SOURCES}
    # Add minimal implementation sources needed for testing
    ../src/core/TaskHeader.cpp
    ../src/core/TaskConfig.cpp
    ../src/core/Utils.cpp
)

# Link libraries
target_link_libraries(task_runner_tests
    PRIVATE
    GTest::gtest
    GTest::gtest_main
    nlohmann_json::nlohmann_json
    yaml-cpp
    spdlog::spdlog
    Threads::Threads
    rt
)

# Add test discovery
include(GoogleTest)
gtest_discover_tests(task_runner_tests)