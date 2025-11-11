#include "schedulers/FIFOScheduler.h"
#include "core/DebugLog.h"
#include <iostream>
#include <cstring>
#include <cerrno>
#include <cstdlib>
#include <sched.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <chrono>
#include <string>

FIFOScheduler::FIFOScheduler()
    : period_ns_(0), current_cycle_(0), initialized_(false) {
    memset(&first_job_arrival_time_, 0, sizeof(first_job_arrival_time_));
}

bool FIFOScheduler::initialize(const SchedulingConfig& config) {
    config_ = config;

    // Convert period to nanoseconds
    period_ns_ = periodToNanoseconds(config_.period_ms);

    // Setup SCHED_FIFO scheduling policy
    if (!setupRealtimeScheduling()) {
        DEBUG_LOG_CERR << "[FIFOScheduler] Failed to setup real-time scheduling" << std::endl;
        return false;
    }

    DEBUG_LOG_COUT << "[FIFOScheduler] Initialized: period=" << config_.period_ms
              << "ms, priority=" << config_.priority
              << ", offset=" << config_.offset_for_phase_ms << "ms" << std::endl;

    return true;
}

bool FIFOScheduler::waitNextCycle(double offset_ms) {
    if (!initialized_) {
        // First cycle: Determine T0 (first job arrival time)
        struct timespec current_time;
        clock_gettime(CLOCK_MONOTONIC, &current_time);

        // Check if phase daemon should be used
        const char* use_phase_daemon_env = std::getenv("USE_PHASE_DAEMON");
        bool use_phase_daemon = (use_phase_daemon_env != nullptr && std::string(use_phase_daemon_env) == "1");

        if (use_phase_daemon) {
            // Query phase daemon for T0
            const char* task_name_env = std::getenv("TASK_NAME");
            if (!task_name_env) {
                ERROR_LOG("[FIFOScheduler] USE_PHASE_DAEMON=1 but TASK_NAME environment variable not set");
                return false;
            }

            uint64_t tv_sec = 0;
            uint64_t tv_nsec = 0;

            if (!queryPhaseDaemon(task_name_env, &tv_sec, &tv_nsec)) {
                // Phase daemon query failed - terminate process
                ERROR_LOG("[FIFOScheduler] Phase daemon query failed for task: " << task_name_env);
                return false;
            }

            // Set first job arrival time directly from daemon response
            first_job_arrival_time_.tv_sec = (time_t)tv_sec;
            first_job_arrival_time_.tv_nsec = (long)tv_nsec;

            DEBUG_LOG_COUT << "[FIFOScheduler] T0 from phase daemon: "
                      << first_job_arrival_time_.tv_sec << "."
                      << first_job_arrival_time_.tv_nsec / 1000000 << "ms" << std::endl;
        } else {
            // Use environment variable or parameter offset (fallback mode)
            double final_offset = (offset_ms != 0.0) ? offset_ms : config_.offset_for_phase_ms;

            first_job_arrival_time_ = alignToHyperPeriod(current_time, final_offset);

            DEBUG_LOG_COUT << "[FIFOScheduler] T0 from environment offset (USE_PHASE_DAEMON=0): "
                      << first_job_arrival_time_.tv_sec << "."
                      << first_job_arrival_time_.tv_nsec / 1000000 << "ms" << std::endl;
        }

        // Sleep until T0 (absolute time)
        int ret = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME,
                                  &first_job_arrival_time_, nullptr);
        if (ret != 0) {
            DEBUG_LOG_CERR << "[FIFOScheduler] clock_nanosleep failed: " << strerror(ret) << std::endl;
            return false;
        }

        initialized_ = true;
        current_cycle_ = 1;  // Next cycle will be 1 (not 0)

        return true;
    }

    // Subsequent cycles: Calculate target time and sleep
    struct timespec target_time = calculateNextCycleTime(0.0);

    // Check for deadline miss
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);

    uint64_t now_ns = (uint64_t)now.tv_sec * 1000000000ULL + now.tv_nsec;
    uint64_t target_ns = (uint64_t)target_time.tv_sec * 1000000000ULL + target_time.tv_nsec;

    if (now_ns >= target_ns) {
        // Deadline missed - skip to next appropriate cycle
        uint64_t base_ns = (uint64_t)first_job_arrival_time_.tv_sec * 1000000000ULL +
                          first_job_arrival_time_.tv_nsec;
        uint64_t new_cycle = (now_ns - base_ns) / period_ns_ + 1;

        DEBUG_LOG_CERR << "[FIFOScheduler] Deadline miss: cycle " << current_cycle_
                  << " -> " << new_cycle << std::endl;

        current_cycle_ = new_cycle;
        target_time = calculateNextCycleTime(0.0);
    }

    // Sleep until target time (absolute)
    int ret = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &target_time, nullptr);
    if (ret != 0) {
        DEBUG_LOG_CERR << "[FIFOScheduler] clock_nanosleep failed: " << strerror(ret) << std::endl;
        return false;
    }

    current_cycle_++;
    return true;
}

void FIFOScheduler::setDeadline(uint64_t deadline_ns) {
    // FIFO mode doesn't use explicit deadlines
    // Deadline is implicitly period in periodic tasks
}

void FIFOScheduler::setPriority(int priority) {
    config_.priority = priority;
    setupRealtimeScheduling();
}

void FIFOScheduler::setCoreAffinity(int core) {
    // User requested no core pinning, so this is a no-op
    // Left here for interface compatibility
}

bool FIFOScheduler::isRealtimeCapable() const {
    return (geteuid() == 0);  // Need root for SCHED_FIFO
}

uint64_t FIFOScheduler::getCurrentCycle() const {
    return current_cycle_;
}

bool FIFOScheduler::setupRealtimeScheduling() {
    struct sched_param param;
    param.sched_priority = config_.priority;

    if (sched_setscheduler(0, SCHED_FIFO, &param) == -1) {
        DEBUG_LOG_CERR << "[FIFOScheduler] sched_setscheduler failed: " << strerror(errno) << std::endl;
        DEBUG_LOG_CERR << "[FIFOScheduler] Note: SCHED_FIFO requires root privileges" << std::endl;
        return false;
    }

    return true;
}

struct timespec FIFOScheduler::calculateNextCycleTime(double offset_ms) {
    // Calculate target_time = first_job_arrival_time + current_cycle * period_ns
    uint64_t base_ns = (uint64_t)first_job_arrival_time_.tv_sec * 1000000000ULL +
                      first_job_arrival_time_.tv_nsec;
    uint64_t target_ns = base_ns + current_cycle_ * period_ns_;

    struct timespec result;
    result.tv_sec = target_ns / 1000000000ULL;
    result.tv_nsec = target_ns % 1000000000ULL;

    return result;
}

struct timespec FIFOScheduler::alignToHyperPeriod(const struct timespec& current_time,
                                                    double offset_ms) {
    // Convert current time to nanoseconds
    uint64_t now_ns = (uint64_t)current_time.tv_sec * 1000000000ULL +
                     current_time.tv_nsec;

    // Ceiling division to next hyper-period boundary
    uint64_t hyper_period_ns = (uint64_t)config_.hyper_period_ms * 1000000ULL;
    uint64_t T0_ns = ((now_ns + hyper_period_ns - 1) / hyper_period_ns) * hyper_period_ns;

    // Apply phase offset (convert ms to ns)
    T0_ns += (uint64_t)(offset_ms * 1000000.0);

    // Convert back to timespec
    struct timespec result;
    result.tv_sec = T0_ns / 1000000000ULL;
    result.tv_nsec = T0_ns % 1000000000ULL;

    return result;
}

uint64_t FIFOScheduler::periodToNanoseconds(int period_ms) const {
    return (uint64_t)period_ms * 1000000ULL;
}

// ===== Phase Daemon Protocol =====

#pragma pack(push, 1)
struct PhaseDaemonRequest {
    char task_name[32];  // Task name (null-terminated)
};

struct PhaseDaemonResponse {
    uint64_t tv_sec;    // Absolute time (seconds)
    uint64_t tv_nsec;   // Absolute time (nanoseconds, 0-999999999)
    int32_t status;     // 0=success, -1=error
    uint32_t reserved;  // Alignment padding
};
#pragma pack(pop)

bool FIFOScheduler::queryPhaseDaemon(const char* task_name,
                                     uint64_t* out_tv_sec,
                                     uint64_t* out_tv_nsec) {
    if (!task_name || !out_tv_sec || !out_tv_nsec) {
        ERROR_LOG("[FIFOScheduler] Invalid parameters for queryPhaseDaemon");
        return false;
    }

    const int MAX_RETRIES = 3;
    const int RETRY_DELAY_MS = 100;
    const char* daemon_socket = "/dev/shm/phase-daemon.sock";

    for (int attempt = 0; attempt < MAX_RETRIES; attempt++) {
        {  // Block scope to allow goto without variable initialization issues
            // Create Unix domain socket
            int sock = socket(AF_UNIX, SOCK_STREAM, 0);
            if (sock < 0) {
                DEBUG_LOG_CERR << "[FIFOScheduler] Failed to create socket: " << strerror(errno) << std::endl;
                goto retry;
            }

            // Setup socket address
            struct sockaddr_un addr;
            memset(&addr, 0, sizeof(addr));
            addr.sun_family = AF_UNIX;
            strncpy(addr.sun_path, daemon_socket, sizeof(addr.sun_path) - 1);

            // Connect to daemon
            if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
                DEBUG_LOG_CERR << "[FIFOScheduler] Connection attempt " << (attempt + 1)
                          << "/" << MAX_RETRIES << " failed: " << strerror(errno) << std::endl;
                close(sock);
                goto retry;
            }

            DEBUG_LOG_COUT << "[FIFOScheduler] Connected to phase daemon at " << daemon_socket << std::endl;

            // Prepare request
            PhaseDaemonRequest request;
            memset(&request, 0, sizeof(request));
            strncpy(request.task_name, task_name, sizeof(request.task_name) - 1);

            // Send request
            if (send(sock, &request, sizeof(request), 0) < 0) {
                DEBUG_LOG_CERR << "[FIFOScheduler] Failed to send request: " << strerror(errno) << std::endl;
                close(sock);
                goto retry;
            }

            // Receive response
            PhaseDaemonResponse response;
            memset(&response, 0, sizeof(response));

            ssize_t bytes_received = recv(sock, &response, sizeof(response), 0);
            close(sock);

            if (bytes_received != sizeof(response)) {
                DEBUG_LOG_CERR << "[FIFOScheduler] Received incorrect response size: "
                          << bytes_received << " bytes (expected " << sizeof(response) << ")" << std::endl;
                goto retry;
            }

            // Check response status
            if (response.status != 0) {
                ERROR_LOG("[FIFOScheduler] Phase daemon returned error status: " << response.status);
                return false;
            }

            // Success: assign output values
            *out_tv_sec = response.tv_sec;
            *out_tv_nsec = response.tv_nsec;

            DEBUG_LOG_COUT << "[FIFOScheduler] Phase daemon response: T0 = "
                      << response.tv_sec << "." << (response.tv_nsec / 1000000) << "ms" << std::endl;

            return true;
        }

    retry:
        if (attempt < MAX_RETRIES - 1) {
            DEBUG_LOG_COUT << "[FIFOScheduler] Retrying in " << RETRY_DELAY_MS << "ms..." << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(RETRY_DELAY_MS));
        }
    }

    // All retries exhausted
    ERROR_LOG("[FIFOScheduler] Failed to query phase daemon after " << MAX_RETRIES << " attempts");
    return false;
}
