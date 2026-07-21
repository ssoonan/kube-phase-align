#pragma once

#include <string>
#include <vector>
#include <map>
#include <cstdint>

// Forward declaration
enum class TaskType;

/**
 * @brief Architecture-specific ticks configuration
 */
struct ArchTicks {
    std::string arch;          // Architecture name ("aadp", "x86", "agx-orin", "rpi4")
    uint64_t ticks;           // CPU/GPU ticks for this architecture

    ArchTicks() : ticks(0) {}
    ArchTicks(const std::string& arch_name, uint64_t tick_count)
        : arch(arch_name), ticks(tick_count) {}
};

/**
 * @brief Task execution phase configuration
 */
struct ExecutionPhase {
    std::string name;                   // Phase name (e.g., "preprocessing", "gpu_inference")
    std::string type;                   // Phase type ("CPU" or "GPU")
    std::vector<ArchTicks> ticks;       // Architecture-specific ticks

    ExecutionPhase() = default;
    ExecutionPhase(const std::string& name, const std::string& type)
        : name(name), type(type) {}

    /**
     * @brief Get ticks for specific architecture
     * @param arch Architecture name
     * @return Ticks for arch, or 0 if not found
     */
    uint64_t getTicksForArch(const std::string& arch) const {
        for (const auto& at : ticks) {
            if (at.arch == arch) {
                return at.ticks;
            }
        }
        return 0;
    }
};

/**
 * @brief Communication endpoint configuration (for inputs)
 */
struct CommEndpoint {
    std::string source_task;           // Input source task name
    size_t size;                      // Data size in bytes

    CommEndpoint() : size(0) {}
    CommEndpoint(const std::string& task, size_t data_size)
        : source_task(task), size(data_size) {}
};

/**
 * @brief Communication configuration
 */
struct CommunicationConfig {
    std::string method;                // Communication method ("SHM" or "UDP")
    std::vector<CommEndpoint> inputs;  // Input endpoints (MIDDLE/SINK only)

    // Output configuration (SOURCE/MIDDLE only)
    size_t output_size;                // Output data size

    CommunicationConfig() : method("SHM"), output_size(0) {}
};

/**
 * @brief Runtime execution configuration
 */
struct RuntimeConfig {
    std::vector<ExecutionPhase> execution_phases;  // Execution phases

    RuntimeConfig() = default;

    /**
     * @brief Get total execution time estimate
     * @param arch Architecture name
     * @param cpu_freq_hz CPU frequency in Hz
     * @param gpu_freq_hz GPU frequency in Hz
     * @return Estimated execution time in microseconds
     */
    double estimateExecutionTime(const std::string& arch,
                                 uint64_t cpu_freq_hz,
                                 uint64_t gpu_freq_hz) const {
        double total_time_us = 0.0;

        for (const auto& phase : execution_phases) {
            uint64_t ticks = phase.getTicksForArch(arch);
            if (ticks == 0) continue;

            if (phase.type == "CPU") {
                total_time_us += (double)ticks / cpu_freq_hz * 1e6;
            } else if (phase.type == "GPU") {
                if (gpu_freq_hz > 0) {
                    total_time_us += (double)ticks / gpu_freq_hz * 1e6;
                }
            }
        }

        return total_time_us;
    }
};

/**
 * @brief Complete task configuration
 *
 * This structure is populated by parsing the task YAML file.
 * Global settings (ARCH, LOGGER_IP, etc.) come from environment variables.
 */
struct TaskConfig {
    // Task identification (from YAML task section)
    std::string name;                   // Task name
    int id;                            // Task ID (generated from name hash or assigned)
    std::string type_str;              // Task type string ("SOURCE", "MIDDLE", "SINK")
    int period_ms;                     // Task period in milliseconds
    std::vector<int> chain_ids;        // Chain IDs this task belongs to

    // Configuration sections (from YAML)
    CommunicationConfig communication; // Communication configuration
    RuntimeConfig runtime;             // Runtime configuration

    // Environment variable-driven settings (not in YAML)
    // These are loaded in loadFromFile() via Utils::getEnvironmentVariable()
    std::string arch;                  // From ARCH env var (default: "aadp")
    std::string logger_ip;             // From LOGGER_IP env var (default: "127.0.0.1")
    int logger_port;                   // From LOGGER_PORT env var (default: 9999)
    std::string sched_type;            // From SCHED_TYPE env var (default: "fifo")
    double sched_runtime_ratio;        // From SCHED_RUNTIME_RATIO env var (default: 0.8)
    int hyper_period_ms;               // From HYPER_PERIOD_MS env var (default: 6600)
    double offset_for_phase_ms;        // From OFFSET_FOR_PHASE_MS env var (default: -1.0, immediate start)
    std::string shm_base_path;         // From SHARED_MEMORY_PATH env var

    TaskConfig()
        : id(0), period_ms(100),
          arch("aadp"), logger_ip("127.0.0.1"), logger_port(9999),
          sched_type("fifo"), sched_runtime_ratio(0.8),
          hyper_period_ms(6600), offset_for_phase_ms(-1.0),
          shm_base_path("/dev/shm/rtacc") {}

    /**
     * @brief Load configuration from YAML file
     *
     * Parses task YAML and loads environment variables.
     *
     * @param config_path Path to YAML configuration file
     * @return true if loading successful
     */
    bool loadFromFile(const std::string& config_path);

    /**
     * @brief Validate configuration parameters
     * @return true if configuration is valid
     */
    bool validate() const;

    /**
     * @brief Get task type enum from type_str
     * @return TaskType enum value
     */
    TaskType getTaskType() const;

    /**
     * @brief Check if this is a SOURCE task
     */
    bool isSource() const { return type_str == "SOURCE"; }

    /**
     * @brief Check if this is a MIDDLE task
     */
    bool isMiddle() const { return type_str == "MIDDLE"; }

    /**
     * @brief Check if this is a SINK task
     */
    bool isSink() const { return type_str == "SINK"; }

    /**
     * @brief Get scheduling policy enum value
     * @return SCHED_FIFO or SCHED_DEADLINE
     */
    int getSchedPolicy() const;

    /**
     * @brief Calculate SCHED_DEADLINE runtime in nanoseconds
     * @return Runtime budget (period * ratio)
     */
    uint64_t getDeadlineRuntimeNs() const {
        return static_cast<uint64_t>(period_ms * 1e6 * sched_runtime_ratio);
    }

    /**
     * @brief Calculate SCHED_DEADLINE period in nanoseconds
     * @return Period in nanoseconds
     */
    uint64_t getDeadlinePeriodNs() const {
        return static_cast<uint64_t>(period_ms * 1e6);
    }

    /**
     * @brief Get SHM path for this task
     * @return Shared memory path (e.g., /dev/shm/rtacc/detection/data)
     */
    std::string getSHMPath() const;

    /**
     * @brief Get SHM path for specific input source task
     * @param source_task Source task name
     * @return Shared memory path for input
     */
    std::string getSHMPathForInput(const std::string& source_task) const;
};

/**
 * @brief Hardware specification (from hardware.yaml)
 */
struct HardwareSpec {
    std::string arch_name;             // Architecture name
    uint64_t cpu_frequency_hz;         // CPU frequency in Hz
    uint64_t gpu_frequency_hz;         // GPU frequency in Hz (0 if no GPU)
    double avg_cycles_per_loop;        // Average cycles per delay loop iteration (supports fractional values like 16.16)

    HardwareSpec()
        : cpu_frequency_hz(2800000000), // Default: 2.8 GHz
          gpu_frequency_hz(0),
          avg_cycles_per_loop(16.0) {}

    HardwareSpec(const std::string& name, uint64_t cpu_freq,
                 uint64_t gpu_freq, double cycles_per_loop)
        : arch_name(name), cpu_frequency_hz(cpu_freq),
          gpu_frequency_hz(gpu_freq), avg_cycles_per_loop(cycles_per_loop) {}
};

/**
 * @brief Logging configuration
 */
struct LoggingConfig {
    std::string logger_ip;         // Logger server IP (env: LOGGER_IP, default: 127.0.0.1)
    int logger_port;               // Logger server port (default: 9999)
    std::string log_base_path;     // Log directory (env: LOG_BASE_PATH, default: logs/)
    std::string task_name;         // Task name for logging
    bool enable_async;             // Enable UDP async logging (default: true)

    LoggingConfig()
        : logger_ip("127.0.0.1"),
          logger_port(9999),
          log_base_path("logs/"),
          enable_async(true) {}
};

/**
 * @brief Individual task execution data
 */
struct TaskData {
    std::string task_name;
    int chain_id;
    uint64_t task_id;
    uint64_t arrival_time_us;
    uint64_t completion_time_us;
    double response_time_us;

    TaskData()
        : chain_id(0), task_id(0), arrival_time_us(0),
          completion_time_us(0), response_time_us(0.0) {}
};

/**
 * @brief Middle task partial response data
 */
struct MiddleTaskData {
    std::string task_name;
    int chain_id;
    uint64_t prev_task_id;
    uint64_t prev_arrival_time_us;
    double partial_response_time_us;

    MiddleTaskData()
        : chain_id(0), prev_task_id(0), prev_arrival_time_us(0),
          partial_response_time_us(0.0) {}
};

/**
 * @brief End-to-end latency data
 */
struct E2EData {
    std::string task_name;         // SINK task name (e.g., "planner")
    int chain_id;
    std::string chain_type;        // "FULL" or "PARTIAL"
    uint64_t producer_task_id;     // Chain start task ID
    uint64_t planner_task_id;      // SINK task ID
    uint64_t arrival_time_us;      // Chain start arrival time
    uint64_t completion_time_us;   // SINK completion time
    double e2e_latency_us;

    E2EData()
        : chain_id(0), producer_task_id(0), planner_task_id(0),
          arrival_time_us(0), completion_time_us(0), e2e_latency_us(0.0) {}
};
