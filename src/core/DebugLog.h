#pragma once

#include <cstdio>
#include <ctime>
#include <sys/time.h>

/**
 * @file DebugLog.h
 * @brief Debug logging macros controlled by build type
 *
 * Usage:
 *   DEBUG_LOG("Task %s started", task_name);
 *   INFO_LOG("Initialized with period %d ms", period);
 *   WARN_LOG("Deadline miss detected");
 *   ERROR_LOG("Failed to initialize: %s", error_msg);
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

} // namespace DebugLog

#ifdef BUILD_TYPE_DEBUG

// Debug mode: All logs enabled with timestamp
#define DEBUG_LOG(fmt, ...) \
    fprintf(stderr, "[%.3f][DEBUG] " fmt "\n", DebugLog::getCurrentTimeMs(), ##__VA_ARGS__)

#define INFO_LOG(fmt, ...) \
    fprintf(stdout, "[%.3f][INFO] " fmt "\n", DebugLog::getCurrentTimeMs(), ##__VA_ARGS__)

#define WARN_LOG(fmt, ...) \
    fprintf(stderr, "[%.3f][WARN] " fmt "\n", DebugLog::getCurrentTimeMs(), ##__VA_ARGS__)

#define ERROR_LOG(fmt, ...) \
    fprintf(stderr, "[%.3f][ERROR] " fmt "\n", DebugLog::getCurrentTimeMs(), ##__VA_ARGS__)

#else

// Production mode: All logs disabled (no-op)
#define DEBUG_LOG(fmt, ...) ((void)0)
#define INFO_LOG(fmt, ...) ((void)0)
#define WARN_LOG(fmt, ...) ((void)0)
#define ERROR_LOG(fmt, ...) ((void)0)

#endif // BUILD_TYPE_DEBUG
