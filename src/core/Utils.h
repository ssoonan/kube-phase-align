#pragma once

#include <cstdint>
#include <ctime>
#include "TaskConfig.h"
#include <string>

/**
 * @brief Utility functions for real-time task execution
 */
namespace Utils {

/**
 * @brief Execute delay cycles with assembly serialization
 *
 * Implements CPU-intensive work simulation with out-of-order execution prevention
 * and dead code elimination prevention, matching the original C implementation.
 *
 * @param cycles Number of CPU cycles to execute
 */
void delay_cycles(uint64_t cycles);

/**
 * @brief Get current time with high precision
 * @param ts Timespec structure to fill
 * @return 0 on success, -1 on error
 */
int getCurrentTime(struct timespec& ts);

/**
 * @brief Convert timespec to microseconds since epoch
 * @param ts Timespec structure
 * @return Time in microseconds
 */
uint64_t timespecToMicroseconds(const struct timespec& ts);

/**
 * @brief Convert microseconds to timespec
 * @param microseconds Time in microseconds since epoch
 * @return Timespec structure
 */
struct timespec microsecondsToTimespec(uint64_t microseconds);

/**
 * @brief Calculate time difference in microseconds
 * @param start Start time
 * @param end End time
 * @return Difference in microseconds
 */
double calculateTimeDifference(const struct timespec& start, const struct timespec& end);

/**
 * @brief Set CPU affinity for current thread
 * @param cpu_core CPU core number (-1 for no affinity)
 * @return true on success, false on error
 */
bool setCpuAffinity(int cpu_core);

/**
 * @brief Set thread scheduling policy and priority
 * @param policy Scheduling policy (SCHED_FIFO, SCHED_NORMAL, etc.)
 * @param priority Thread priority (1-99 for real-time)
 * @return true on success, false on error
 */
bool setSchedulingPolicy(int policy, int priority);

/**
 * @brief Set thread scheduling for SCHED_DEADLINE
 * @param runtime_ns Runtime budget in nanoseconds
 * @param deadline_ns Deadline in nanoseconds
 * @param period_ns Period in nanoseconds
 * @return true on success, false on error
 */
bool setDeadlineScheduling(uint64_t runtime_ns, uint64_t deadline_ns, uint64_t period_ns);

/**
 * @brief Parse service address string
 * @param service Service string (e.g., "planner-service:5558")
 * @param host Output host string
 * @param port Output port number
 * @return true if parsing successful
 */
bool parseServiceAddress(const std::string& service, std::string& host, int& port);

/**
 * @brief Convert string to scheduling policy enum
 * @param policy_str Policy string ("FIFO", "DEADLINE", "NORMAL")
 * @return Scheduling policy value
 */
int stringToSchedulingPolicy(const std::string& policy_str);

/**
 * @brief Convert string to communication protocol enum
 * @param protocol_str Protocol string ("UDP", "TCP", "SHARED_MEMORY")
 * @return Communication protocol enum
 */

/**
 * @brief Get environment variable with default value
 * @param var_name Environment variable name
 * @param default_value Default value if variable not set
 * @return Environment variable value or default
 */
std::string getEnvironmentVariable(const std::string& var_name, const std::string& default_value = "");

/**
 * @brief Convert environment variable to double
 * @param var_name Environment variable name
 * @param default_value Default value if variable not set or invalid
 * @return Environment variable value as double
 */
double getEnvironmentVariableAsDouble(const std::string& var_name, double default_value = 0.0);

/**
 * @brief Convert environment variable to integer
 * @param var_name Environment variable name
 * @param default_value Default value if variable not set or invalid
 * @return Environment variable value as integer
 */
int getEnvironmentVariableAsInt(const std::string& var_name, int default_value = 0);

/**
 * @brief Check if current process has real-time capabilities
 * @return true if real-time capable, false otherwise
 */
bool hasRealtimeCapabilities();

/**
 * @brief Get available CPU cores count
 * @return Number of available CPU cores
 */
int getAvailableCpuCores();

/**
 * @brief Calculate deterministic arrival time
 *
 * Implements the same logic as the original C system:
 * base_time + (task_id - 1) * period_ms * 1000 (microseconds)
 *
 * @param base_time_us Base time in microseconds
 * @param task_id Task sequence ID
 * @param period_ms Task period in milliseconds
 * @return Deterministic arrival time in microseconds
 */
uint64_t calculateDeterministicArrivalTime(uint64_t base_time_us, uint64_t task_id, int period_ms);

/**
 * @brief Align time to hyper-period boundary
 * @param current_time_us Current time in microseconds
 * @param hyper_period_ms Hyper-period in milliseconds
 * @param offset_ms Phase offset in milliseconds
 * @return Aligned time in microseconds
 */
uint64_t alignToHyperPeriod(uint64_t current_time_us, int hyper_period_ms, double offset_ms = 0.0);

/**
 * @brief Load hardware specification from hardware.yaml
 *
 * Parses hardware.yaml file to load architecture-specific parameters:
 * - CPU frequency
 * - GPU frequency
 * - Average cycles per loop iteration
 *
 * @param arch Architecture name ("aadp", "x86", "agx-orin", "rpi4")
 * @param hardware_yaml_path Path to hardware.yaml (default: "config/hardware.yaml")
 * @return HardwareSpec structure
 */
HardwareSpec loadHardwareSpec(const std::string& arch,
                              const std::string& hardware_yaml_path = "config/hardware.yaml");

/**
 * @brief Get or load hardware specification (cached)
 *
 * Returns cached HardwareSpec if available, otherwise loads from YAML once.
 * Subsequent calls return cached value without file I/O.
 *
 * @param arch Architecture name ("aadp", "x86", "agx-orin", "rpi4")
 * @return HardwareSpec structure (cached)
 */
HardwareSpec getOrLoadHardwareSpec(const std::string& arch);

/**
 * @brief Delay for GPU simulation
 *
 * Simulates GPU workload by sleeping for calculated duration.
 *
 * @param gpu_ticks GPU ticks to simulate
 * @param gpu_frequency_hz GPU frequency in Hz
 */
void delay_gpu(uint64_t gpu_ticks, uint64_t gpu_frequency_hz);

/**
 * @brief Calculate task ID from task name (simple hash)
 * @param task_name Task name string
 * @return Task ID (uint32_t)
 */
uint32_t calculateTaskId(const std::string& task_name);

} // namespace Utils