#pragma once

#include <cstdio>
#include <ctime>
#include <sys/time.h>
#include <iostream>

/**
 * @file DebugLog.h
 * @brief Debug logging macros controlled by build type
 *
 * Usage (printf-style):
 *   DEBUG_LOG("Task %s started", task_name);
 *   INFO_LOG("Initialized with period %d ms", period);
 *   WARN_LOG("Deadline miss detected");
 *   ERROR_LOG("Failed to initialize: %s", error_msg);
 *
 * Usage (iostream-style):
 *   DEBUG_LOG_COUT << "Task started" << std::endl;
 *   DEBUG_LOG_CERR << "Error: " << error_msg << std::endl;
 *
 * Build types:
 *   - DEBUG:      All logs enabled (stderr/stdout)
 *   - PRODUCTION: All logs disabled (no-op)
 *
 * Note: This is separate from performance logging (AsyncLogger)
 *       which logs individual/middle/E2E response times to files.
 */

namespace DebugLog {

// Get current timestamp in milliseconds
inline double getCurrentTimeMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1000000.0;
}

// Timestamped stream helper class
class TimestampedStream {
public:
    explicit TimestampedStream(std::ostream& stream) : stream_(stream), first_(true) {}

    template<typename T>
    TimestampedStream& operator<<(const T& value) {
        if (first_) {
            stream_ << "[" << std::fixed << getCurrentTimeMs() << "][DEBUG] ";
            first_ = false;
        }
        stream_ << value;
        return *this;
    }

    // Handle std::endl and other manipulators
    TimestampedStream& operator<<(std::ostream& (*manip)(std::ostream&)) {
        if (first_) {
            stream_ << "[" << std::fixed << getCurrentTimeMs() << "][DEBUG] ";
            first_ = false;
        }
        manip(stream_);
        first_ = true; // Reset for next line
        return *this;
    }

private:
    std::ostream& stream_;
    bool first_;
};

} // namespace DebugLog

#ifdef BUILD_TYPE_DEBUG

// ===== Printf-style macros (with timestamp) =====
#define DEBUG_LOG(fmt, ...) \
    fprintf(stderr, "[%.3f][DEBUG] " fmt "\n", DebugLog::getCurrentTimeMs(), ##__VA_ARGS__)

#define INFO_LOG(fmt, ...) \
    fprintf(stdout, "[%.3f][INFO] " fmt "\n", DebugLog::getCurrentTimeMs(), ##__VA_ARGS__)

#define WARN_LOG(fmt, ...) \
    fprintf(stderr, "[%.3f][WARN] " fmt "\n", DebugLog::getCurrentTimeMs(), ##__VA_ARGS__)

#define ERROR_LOG(fmt, ...) \
    fprintf(stderr, "[%.3f][ERROR] " fmt "\n", DebugLog::getCurrentTimeMs(), ##__VA_ARGS__)

// ===== Iostream-style macros (for std::cout/std::cerr replacement) =====
#define DEBUG_LOG_COUT DebugLog::TimestampedStream(std::cout)
#define DEBUG_LOG_CERR DebugLog::TimestampedStream(std::cerr)

#else

// ===== Production mode: All logs disabled (no-op) =====

// Null stream that discards all output
namespace DebugLog {
    class NullStream {
    public:
        template<typename T>
        NullStream& operator<<(const T&) { return *this; }
        NullStream& operator<<(std::ostream& (*)(std::ostream&)) { return *this; }
    };
    static NullStream null_stream;
}

// Printf-style: compile away completely
#define DEBUG_LOG(fmt, ...) ((void)0)
#define INFO_LOG(fmt, ...) ((void)0)
#define WARN_LOG(fmt, ...) ((void)0)
#define ERROR_LOG(fmt, ...) ((void)0)

// Iostream-style: use null stream (zero overhead at runtime)
#define DEBUG_LOG_COUT DebugLog::null_stream
#define DEBUG_LOG_CERR DebugLog::null_stream

#endif // BUILD_TYPE_DEBUG
