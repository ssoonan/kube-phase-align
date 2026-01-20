/*
 * Phase Core - Common logic for phase alignment
 *
 * This module provides reusable functions for phase alignment across
 * different deployment modes (LD_PRELOAD and OCI Hook).
 *
 * Key Functions:
 *   - phase_core_query_daemon: Query phase daemon for T0 and phase offset
 *   - phase_core_wait_until: Block until T0 (absolute time)
 *   - phase_core_add_offset: Add nanosecond offset to timespec (with overflow handling)
 */

#ifndef PHASE_CORE_H
#define PHASE_CORE_H

#include <stdint.h>
#include <time.h>
#include <stdbool.h>

/*
 * Logging Macros
 *
 * CRITICAL_LOG: Always printed (errors, fatal issues)
 * DEBUG_LOG: Only printed when PHASE_HOOK_DEBUG=1 environment variable is set
 *
 * Performance note:
 * - Static variable caching ensures zero overhead after first check
 * - In production (debug disabled), only a single if-check is executed
 */

// Critical messages: always print
#define CRITICAL_LOG(fmt, ...) \
    fprintf(stderr, "[PhaseCore] " fmt, ##__VA_ARGS__)

// Debug messages: only print when PHASE_HOOK_DEBUG=1
#define DEBUG_LOG(fmt, ...) do { \
    static int debug_enabled = -1; \
    if (debug_enabled == -1) { \
        const char *env = getenv("PHASE_HOOK_DEBUG"); \
        debug_enabled = (env != NULL && env[0] != '0'); \
    } \
    if (debug_enabled) { \
        struct timespec ts; \
        clock_gettime(CLOCK_MONOTONIC, &ts); \
        double timestamp_us = ts.tv_sec * 1e6 + ts.tv_nsec / 1e3; \
        fprintf(stderr, "[%.3f][DEBUG] " fmt, timestamp_us / 1000.0, ##__VA_ARGS__); \
    } \
} while(0)

/**
 * Phase alignment result structure
 */
typedef struct {
    struct timespec t0;           // Absolute start time (CLOCK_MONOTONIC)
    uint64_t phase_offset_ns;     // Phase offset in nanoseconds
    int status;                   // 0=success, -1=error
} phase_alignment_result_t;

/**
 * Query phase daemon for T0 and phase offset
 *
 * @param task_name Task name (e.g., "detection")
 * @param socket_path Socket path (NULL = use default)
 * @param result Output structure for alignment result
 * @return 0 on success, -1 on error
 *
 * This function:
 * - Connects to phase daemon via Unix domain socket
 * - Sends task name request
 * - Receives T0 (absolute time) and phase offset
 * - Retries up to 3 times with 100ms delay on failure
 */
int phase_core_query_daemon(const char *task_name,
                            const char *socket_path,
                            phase_alignment_result_t *result);

/**
 * Wait until T0 (blocking)
 *
 * @param t0 Target time (absolute, CLOCK_MONOTONIC)
 * @return 0 on success, -1 on error
 *
 * Uses clock_nanosleep(TIMER_ABSTIME) to sleep until the specified time.
 */
int phase_core_wait_until(const struct timespec *t0);

/**
 * Add nanosecond offset to timespec (with overflow handling)
 *
 * @param base Base time
 * @param offset_ns Offset in nanoseconds
 * @param result Output timespec
 *
 * Handles nanosecond overflow correctly:
 * - If nsec >= 1e9, increments sec and wraps nsec
 */
void phase_core_add_offset(const struct timespec *base,
                          uint64_t offset_ns,
                          struct timespec *result);

/**
 * Calculate offset between two timespecs (t1 - t0) in nanoseconds
 *
 * @param t1 Later time
 * @param t0 Earlier time
 * @return Difference in nanoseconds (can be negative)
 */
int64_t phase_core_timespec_diff_ns(const struct timespec *t1,
                                    const struct timespec *t0);

#endif /* PHASE_CORE_H */
