/*
 * Phase Client - Shared phase daemon communication logic
 *
 * This module provides the common interface for querying the phase daemon
 * to obtain T0 (target activation time) for a given task.
 *
 * Used by:
 *   - phase-wrapper.c (NRI wrapper approach)
 *   - libphase_hook.c (LD_PRELOAD approach)
 */

#ifndef PHASE_CLIENT_H
#define PHASE_CLIENT_H

#include <time.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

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
    fprintf(stderr, "[PhaseHook] " fmt, ##__VA_ARGS__)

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
 * Query phase daemon for T0 (target activation time) and phase offset
 *
 * @param task_name Task name to query (e.g., "detection")
 * @param t0 Output timespec for T0 (absolute time, CLOCK_MONOTONIC)
 * @param phase_offset_ns Output phase offset in nanoseconds (can be NULL if not needed)
 * @return 0 on success, -1 on failure
 *
 * Implementation:
 * - Connects to phase daemon via Unix domain socket
 * - Sends task name in binary protocol
 * - Receives T0 (sec, nsec) and phase offset response
 * - Retries up to 3 times with 100ms delay on failure
 */
int query_phase_daemon(const char *task_name, struct timespec *t0, uint64_t *phase_offset_ns);

#endif /* PHASE_CLIENT_H */
