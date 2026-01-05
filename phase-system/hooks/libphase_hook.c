/*
 * Phase Hook - LD_PRELOAD library for transparent phase alignment
 *
 * This library intercepts clock_nanosleep() calls and performs phase alignment
 * on the first invocation. Subsequent calls pass through to the original function.
 *
 * Usage:
 *   LD_PRELOAD=/opt/nri/hooks/libphase_hook.so TASK_NAME=detection /app/main
 *
 * Environment Variables:
 *   TASK_NAME - Task name for phase daemon query (required)
 *
 * Architecture:
 *   - Hooks clock_nanosleep() using dlsym(RTLD_NEXT)
 *   - Thread-local storage tracks first call per thread
 *   - First call: query phase daemon, sleep until T0, then call original
 *   - Subsequent calls: direct passthrough to original function
 */

#define _GNU_SOURCE
#include <dlfcn.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <stdbool.h>
#include <errno.h>

#include "phase_client.h"

// Thread-local storage: track whether phase alignment has been performed
static __thread bool phase_aligned = false;

// Thread-local storage: store calculated offset (T0 - original_request) for subsequent calls
static __thread int64_t stored_offset_ns = 0;

// Original clock_nanosleep function pointer
typedef int (*clock_nanosleep_fn)(clockid_t, int, const struct timespec *, struct timespec *);
static clock_nanosleep_fn original_clock_nanosleep = NULL;

// One-time initialization flag (thread-safe)
static pthread_once_t init_once = PTHREAD_ONCE_INIT;

/**
 * Initialize the original clock_nanosleep function pointer
 * Called exactly once using pthread_once
 */
static void init_original_function(void) {
    original_clock_nanosleep = (clock_nanosleep_fn)dlsym(RTLD_NEXT, "clock_nanosleep");
    if (!original_clock_nanosleep) {
        CRITICAL_LOG("FATAL: dlsym(clock_nanosleep) failed: %s\n", dlerror());
        exit(1);
    }
    DEBUG_LOG("Initialized: original clock_nanosleep found\n");
}

/**
 * Hooked clock_nanosleep - intercepts all calls to clock_nanosleep()
 *
 * On first call (per thread):
 *   1. Query phase daemon for T0
 *   2. Calculate offset = T0 - original_request
 *   3. Sleep until T0 using TIMER_ABSTIME
 *   4. Store offset for subsequent calls
 *
 * On subsequent calls:
 *   - Apply stored offset to all TIMER_ABSTIME calls
 */
int clock_nanosleep(clockid_t clock_id, int flags,
                   const struct timespec *request,
                   struct timespec *remain) {
    // Lazy initialization of original function pointer
    pthread_once(&init_once, init_original_function);

    // Phase alignment logic (only on first TIMER_ABSTIME call)
    if (!phase_aligned && (flags & TIMER_ABSTIME)) {
        phase_aligned = true;

        // Get task name from environment variable
        const char *task_name = getenv("TASK_NAME");
        if (!task_name) {
            CRITICAL_LOG("WARNING: TASK_NAME not set, skipping phase alignment\n");
            goto call_original;
        }

        DEBUG_LOG("First TIMER_ABSTIME clock_nanosleep() call detected for task: %s\n", task_name);

        // Query phase daemon for T0 (target activation time)
        struct timespec t0;
        uint64_t phase_offset_ns = 0;  // TODO: Remove this parameter from daemon (not used)
        if (query_phase_daemon(task_name, &t0, &phase_offset_ns) != 0) {
            CRITICAL_LOG("WARNING: Failed to query phase daemon, skipping alignment\n");
            goto call_original;
        }

        // Calculate offset = T0 - original_request
        // This offset represents the actual wait time adjusted for phase alignment
        if (request != NULL && (flags & TIMER_ABSTIME)) {
            // Convert both to nanoseconds for calculation
            int64_t t0_ns = (int64_t)t0.tv_sec * 1000000000L + (int64_t)t0.tv_nsec;
            int64_t request_ns = (int64_t)request->tv_sec * 1000000000L + (int64_t)request->tv_nsec;

            // Store the offset (T0 - request)
            stored_offset_ns = t0_ns - request_ns;

            DEBUG_LOG("Calculated offset from T0 - request: %ld ns\n", stored_offset_ns);
            DEBUG_LOG("  Original request: %ld.%09ld\n", request->tv_sec, request->tv_nsec);
            DEBUG_LOG("  T0 from daemon:   %ld.%09ld\n", t0.tv_sec, t0.tv_nsec);
        }

        DEBUG_LOG("Phase alignment: sleeping until T0=%ld.%09ld\n", t0.tv_sec, t0.tv_nsec);

        // Sleep until T0 using absolute time (CLOCK_MONOTONIC)
        int ret = original_clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t0, NULL);
        if (ret != 0) {
            if (ret == EINTR) {
                DEBUG_LOG("WARNING: Phase alignment interrupted\n");
            } else {
                CRITICAL_LOG("WARNING: Phase alignment sleep failed: %s\n", strerror(ret));
            }
        } else {
            DEBUG_LOG("Phase alignment complete\n");
        }
    }

call_original:
    // Apply stored offset for TIMER_ABSTIME calls (after first alignment)
    if (phase_aligned && (flags & TIMER_ABSTIME) && stored_offset_ns != 0 && request != NULL) {
        // Convert request to nanoseconds
        int64_t request_ns = (int64_t)request->tv_sec * 1000000000L + (int64_t)request->tv_nsec;

        // Apply offset
        int64_t adjusted_ns = request_ns + stored_offset_ns;

        // Convert back to timespec
        struct timespec adjusted_request;
        adjusted_request.tv_sec = adjusted_ns / 1000000000L;
        adjusted_request.tv_nsec = adjusted_ns % 1000000000L;

        // Handle negative nanoseconds (if offset was negative)
        if (adjusted_request.tv_nsec < 0) {
            adjusted_request.tv_sec -= 1;
            adjusted_request.tv_nsec += 1000000000L;
        }

        DEBUG_LOG("Applying stored offset: %ld.%09ld -> %ld.%09ld (offset=%ld ns)\n",
                request->tv_sec, request->tv_nsec,
                adjusted_request.tv_sec, adjusted_request.tv_nsec,
                stored_offset_ns);

        // Call original with adjusted time
        return original_clock_nanosleep(clock_id, flags, &adjusted_request, remain);
    }

    // Call original clock_nanosleep with original parameters
    return original_clock_nanosleep(clock_id, flags, request, remain);
}
