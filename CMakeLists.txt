cmake_minimum_required(VERSION 3.16)
project(TaskRunner VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Compiler flags for real-time performance
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG -march=native -mtune=native")
set(CMAKE_CXX_FLAGS_DEBUG "-O0 -g -DDEBUG")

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
    # src/core/TaskRunner.cpp  # TODO: implement
    # src/core/TaskFactory.cpp  # TODO: implement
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
    # src/loggers/AsyncLogger.cpp  # TODO: implement
)

# Create main executable
add_executable(task-runner
    src/main.cpp
    ${CORE_SOURCES}
    ${SCHEDULER_SOURCES}
    ${WORKLOAD_SOURCES}
    ${COMMUNICATOR_SOURCES}
    ${LOGGER_SOURCES}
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
install(TARGETS task-runner
    RUNTIME DESTINATION bin
)

install(DIRECTORY config/
    DESTINATION share/task-runner/config
    FILES_MATCHING PATTERN "*.json" PATTERN "*.yaml"
)