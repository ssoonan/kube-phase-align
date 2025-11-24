#include "core/Utils.h"
#include "core/TaskConfig.h"
#include "core/DebugLog.h"
#include <cstdint>
#include <ctime>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <fstream>
#include <functional>
#include <map>
#include <yaml-cpp/yaml.h>

namespace Utils {

// Static cache for HardwareSpec to avoid repeated YAML parsing
static std::map<std::string, HardwareSpec> g_hardware_spec_cache;

// Architecture-specific cycle measurement code
#if defined(__x86_64__) || defined(__amd64__)
// Intel/AMD x86_64용 기준 코드
static inline uint64_t standard_code(uint64_t acc) {
    asm volatile(
        "addq $1, %0\n\t""addq $1, %0\n\t""addq $1, %0\n\t""addq $1, %0\n\t"
        "addq $1, %0\n\t""addq $1, %0\n\t""addq $1, %0\n\t""addq $1, %0\n\t"
        "subq $1, %0\n\t""subq $1, %0\n\t""subq $1, %0\n\t""subq $1, %0\n\t"
        "subq $1, %0\n\t""subq $1, %0\n\t""subq $1, %0\n\t""subq $1, %0\n\t"
        : "+r"(acc)
        :
        : "cc"
    );
    return acc;
}
#elif defined(__aarch64__)
// ARM aarch64용 기준 코드
static inline uint64_t standard_code(uint64_t acc) {
    asm volatile(
        "add %0, %0, #1\n\t""add %0, %0, #1\n\t""add %0, %0, #1\n\t""add %0, %0, #1\n\t"
        "add %0, %0, #1\n\t""add %0, %0, #1\n\t""add %0, %0, #1\n\t""add %0, %0, #1\n\t"
        "sub %0, %0, #1\n\t""sub %0, %0, #1\n\t""sub %0, %0, #1\n\t""sub %0, %0, #1\n\t"
        "sub %0, %0, #1\n\t""sub %0, %0, #1\n\t""sub %0, %0, #1\n\t""sub %0, %0, #1\n\t"
        : "+r"(acc)
        :
        :
    );
    return acc;
}
#else
#error "Unsupported architecture. Only x86_64 and aarch64 are supported."
#endif

void delay_cycles(uint64_t cycles) {
    // Load hardware spec to get avg_cycles_per_loop
    std::string arch = getEnvironmentVariable("ARCH", "aadp");
    HardwareSpec hw_spec = getOrLoadHardwareSpec(arch);  // ✅ Cached version

    uint64_t loops = static_cast<uint64_t>(std::round(cycles / hw_spec.avg_cycles_per_loop));
    static volatile uint64_t sink;
    uint64_t acc = 1;

    for (uint64_t i = 0; i < loops; i++) {
        acc = standard_code(acc);
    }

    sink = acc;  // Prevent DCE
}

void delay_gpu(uint64_t gpu_ticks, uint64_t gpu_frequency_hz) {
    if (gpu_frequency_hz == 0) {
        // No GPU, skip
        return;
    }

    double duration_sec = static_cast<double>(gpu_ticks) / gpu_frequency_hz;
    uint64_t duration_ns = static_cast<uint64_t>(duration_sec * 1e9);

    struct timespec ts = {
        .tv_sec = static_cast<time_t>(duration_ns / 1000000000ULL),
        .tv_nsec = static_cast<long>(duration_ns % 1000000000ULL)
    };

    clock_nanosleep(CLOCK_MONOTONIC, 0, &ts, nullptr);
}

int getCurrentTime(struct timespec& ts) {
    return clock_gettime(CLOCK_MONOTONIC, &ts);
}

uint64_t timespecToMicroseconds(const struct timespec& ts) {
    return static_cast<uint64_t>(ts.tv_sec) * 1000000ULL +
           static_cast<uint64_t>(ts.tv_nsec) / 1000ULL;
}

struct timespec microsecondsToTimespec(uint64_t microseconds) {
    struct timespec ts;
    ts.tv_sec = static_cast<time_t>(microseconds / 1000000ULL);
    ts.tv_nsec = static_cast<long>((microseconds % 1000000ULL) * 1000ULL);
    return ts;
}

double calculateTimeDifference(const struct timespec& start, const struct timespec& end) {
    uint64_t start_us = timespecToMicroseconds(start);
    uint64_t end_us = timespecToMicroseconds(end);
    return static_cast<double>(end_us - start_us);
}

std::string getEnvironmentVariable(const std::string& var_name, const std::string& default_value) {
    const char* value = std::getenv(var_name.c_str());
    return value ? std::string(value) : default_value;
}

double getEnvironmentVariableAsDouble(const std::string& var_name, double default_value) {
    const char* value = std::getenv(var_name.c_str());
    if (!value) {
        return default_value;
    }

    try {
        return std::stod(std::string(value));
    } catch (...) {
        return default_value;
    }
}

int getEnvironmentVariableAsInt(const std::string& var_name, int default_value) {
    const char* value = std::getenv(var_name.c_str());
    if (!value) {
        return default_value;
    }

    try {
        return std::stoi(std::string(value));
    } catch (...) {
        return default_value;
    }
}

uint64_t calculateDeterministicArrivalTime(uint64_t base_time_us, uint64_t task_id, int period_ms) {
    // base_time + (task_id - 1) * period_ms * 1000 (microseconds)
    return base_time_us + (task_id - 1) * static_cast<uint64_t>(period_ms) * 1000ULL;
}

uint64_t alignToHyperPeriod(uint64_t current_time_us, int hyper_period_ms, double offset_ms) {
    uint64_t hyper_period_us = static_cast<uint64_t>(hyper_period_ms) * 1000ULL;
    uint64_t offset_us = static_cast<uint64_t>(offset_ms * 1000.0);

    // Align to next hyper-period boundary
    uint64_t aligned = ((current_time_us + hyper_period_us - 1) / hyper_period_us) * hyper_period_us;

    // Add offset
    return aligned + offset_us;
}

HardwareSpec loadHardwareSpec(const std::string& arch, const std::string& hardware_yaml_path) {
    HardwareSpec spec;
    spec.arch_name = arch;

    try {
        YAML::Node config = YAML::LoadFile(hardware_yaml_path);

        if (!config["architectures"] || !config["architectures"][arch]) {
            DEBUG_LOG_CERR << "[Utils] Architecture '" << arch << "' not found in hardware.yaml, using defaults" << std::endl;
            return spec;
        }

        YAML::Node arch_node = config["architectures"][arch];

        if (arch_node["cpu_frequency_hz"]) {
            spec.cpu_frequency_hz = arch_node["cpu_frequency_hz"].as<uint64_t>();
        }

        if (arch_node["gpu_frequency_hz"]) {
            spec.gpu_frequency_hz = arch_node["gpu_frequency_hz"].as<uint64_t>();
        }

        if (arch_node["avg_cycles_per_loop"]) {
            spec.avg_cycles_per_loop = arch_node["avg_cycles_per_loop"].as<double>();
        }

    } catch (const YAML::Exception& e) {
        DEBUG_LOG_CERR << "[Utils] Failed to load hardware.yaml: " << e.what() << std::endl;
        DEBUG_LOG_CERR << "[Utils] Using default values for " << arch << std::endl;
    }

    return spec;
}

HardwareSpec getOrLoadHardwareSpec(const std::string& arch) {
    // Check if already cached
    auto it = g_hardware_spec_cache.find(arch);
    if (it != g_hardware_spec_cache.end()) {
        return it->second;
    }

    // Not cached, load from file
    HardwareSpec spec = loadHardwareSpec(arch);

    // Cache for future calls
    g_hardware_spec_cache[arch] = spec;

    return spec;
}

uint32_t calculateTaskId(const std::string& task_name) {
    // Simple hash function (FNV-1a)
    uint32_t hash = 2166136261u;
    for (char c : task_name) {
        hash ^= static_cast<uint32_t>(c);
        hash *= 16777619u;
    }
    return hash;
}

} // namespace Utils
