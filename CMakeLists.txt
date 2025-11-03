cmake_minimum_required(VERSION 3.16)
project(TaskRunner VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Build type configuration
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Production" CACHE STRING "Build type (Debug or Production)" FORCE)
endif()

message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")

# Compiler flags for DEBUG mode (debug logging enabled)
set(CMAKE_CXX_FLAGS_DEBUG "-O0 -g -DDEBUG -DBUILD_TYPE_DEBUG")

# Compiler flags for PRODUCTION mode (debug logging disabled)
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG -march=native -mtune=native")
set(CMAKE_CXX_FLAGS_PRODUCTION "-O3 -DNDEBUG -march=native -mtune=native")

# Map build types
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS_DEBUG}")
    add_definitions(-DBUILD_TYPE_DEBUG)
elseif(CMAKE_BUILD_TYPE STREQUAL "Production")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS_PRODUCTION}")
else()
    # Default to Production
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS_PRODUCTION}")
endif()

# Find required packages
find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)

# Find nlohmann/json
find_package(nlohmann_json QUIET)
if(NOT nlohmann_json_FOUND)
    include(FetchContent)
    FetchContent_Declare(json
        URL https://github.com/nlohmann/json/releases/download/v3.11.2/json.tar.xz)
    FetchContent_MakeAvailable(json)
endif()

# Find yaml-cpp
find_package(yaml-cpp QUIET)
if(NOT yaml-cpp_FOUND)
    include(FetchContent)
    FetchContent_Declare(yaml-cpp
        GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
        GIT_TAG yaml-cpp-0.7.0)
    FetchContent_MakeAvailable(yaml-cpp)
endif()

# Find spdlog
find_package(spdlog QUIET)
if(NOT spdlog_FOUND)
    include(FetchContent)
    FetchContent_Declare(spdlog
        GIT_REPOSITORY https://github.com/gabime/spdlog.git
        GIT_TAG v1.12.0)
    FetchContent_MakeAvailable(spdlog)
endif()

# Include directories
include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/interfaces
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core
    ${CMAKE_CURRENT_SOURCE_DIR}/src/schedulers
    ${CMAKE_CURRENT_SOURCE_DIR}/src/workloads
    ${CMAKE_CURRENT_SOURCE_DIR}/src/communicators
    ${CMAKE_CURRENT_SOURCE_DIR}/src/loggers
)

# Source files
set(CORE_SOURCES
    src/core/Utils.cpp
    src/core/TaskConfig.cpp
    src/core/TaskRunner.cpp
    src/core/TaskFactory.cpp
    # src/core/TaskHeader.cpp  # Header-only, no cpp needed
)

set(SCHEDULER_SOURCES
    src/schedulers/FIFOScheduler.cpp
)

set(WORKLOAD_SOURCES
    src/workloads/SourceWorkload.cpp
    src/workloads/MiddleWorkload.cpp
    src/workloads/SinkWorkload.cpp
)

set(COMMUNICATOR_SOURCES
    src/communicators/SHMCommunicator.cpp
    # src/communicators/UDPCommunicator.cpp  # TODO: implement
)

set(LOGGER_SOURCES
    src/loggers/AsyncLogger.cpp
)

# Create main executable (legacy test)
add_executable(task-runner
    src/main.cpp
    ${CORE_SOURCES}
    ${SCHEDULER_SOURCES}
    ${WORKLOAD_SOURCES}
    ${COMMUNICATOR_SOURCES}
    ${LOGGER_SOURCES}
)

# Create production task-runner executable
add_executable(task-runner-main
    src/task_runner_main.cpp
    ${CORE_SOURCES}
    ${SCHEDULER_SOURCES}
    ${WORKLOAD_SOURCES}
    ${COMMUNICATOR_SOURCES}
    ${LOGGER_SOURCES}
)

# Create logger server executable
add_executable(logger-server
    src/logger_server.cpp
)

# Create simple chain test
add_executable(test-simple-chain
    src/test_simple_chain.cpp
    ${CORE_SOURCES}
    ${SCHEDULER_SOURCES}
    ${WORKLOAD_SOURCES}
    ${COMMUNICATOR_SOURCES}
)

# Link libraries
target_link_libraries(task-runner
    PRIVATE
    nlohmann_json::nlohmann_json
    yaml-cpp
    spdlog::spdlog
    Threads::Threads
    rt  # for real-time functions
)

target_link_libraries(task-runner-main
    PRIVATE
    nlohmann_json::nlohmann_json
    yaml-cpp
    spdlog::spdlog
    Threads::Threads
    rt
)

target_link_libraries(logger-server
    PRIVATE
    Threads::Threads
)

target_link_libraries(test-simple-chain
    PRIVATE
    yaml-cpp
    Threads::Threads
    rt
)

# Create TaskConfig parser test
add_executable(test-taskconfig
    src/test_taskconfig.cpp
    ${CORE_SOURCES}
)

target_link_libraries(test-taskconfig
    PRIVATE
    yaml-cpp
    Threads::Threads
    rt
)

# Create Chain 1 test
add_executable(test-chain1
    src/test_chain1.cpp
    ${CORE_SOURCES}
    ${SCHEDULER_SOURCES}
    ${WORKLOAD_SOURCES}
    ${COMMUNICATOR_SOURCES}
)

target_link_libraries(test-chain1
    PRIVATE
    yaml-cpp
    Threads::Threads
    rt
)

# Create scheduler test
add_executable(test-scheduler
    src/test_scheduler.cpp
    ${CORE_SOURCES}
    ${SCHEDULER_SOURCES}
)

target_link_libraries(test-scheduler
    PRIVATE
    yaml-cpp
    Threads::Threads
    rt
)

# Create source workload periodic test
add_executable(test-source-periodic
    src/test_source_periodic.cpp
    ${CORE_SOURCES}
    ${SCHEDULER_SOURCES}
    ${WORKLOAD_SOURCES}
    ${COMMUNICATOR_SOURCES}
)

target_link_libraries(test-source-periodic
    PRIVATE
    yaml-cpp
    Threads::Threads
    rt
)

# Create Chain 1 periodic test
add_executable(test-chain1-periodic
    src/test_chain1_periodic.cpp
    ${CORE_SOURCES}
    ${SCHEDULER_SOURCES}
    ${WORKLOAD_SOURCES}
    ${COMMUNICATOR_SOURCES}
)

target_link_libraries(test-chain1-periodic
    PRIVATE
    yaml-cpp
    Threads::Threads
    rt
)

# Enable testing
# TODO: Uncomment when tests are ready
# enable_testing()
# find_package(GTest QUIET)
# if(GTest_FOUND)
#     add_subdirectory(tests)
# endif()

# Install targets
install(TARGETS task-runner task-runner-main logger-server
    RUNTIME DESTINATION bin
)

install(DIRECTORY config/
    DESTINATION share/task-runner/config
    FILES_MATCHING PATTERN "*.json" PATTERN "*.yaml"
)