/*
 * Phase Hook - LD_PRELOAD library for transparent phase alignment
 *
 * This library intercepts clock_nanosleep() calls and performs phase alignment
 * on the first invocation. Subsequent calls apply the stored offset.
 *
 * Usage:
 *   LD_PRELOAD=/opt/nri/hooks/libphase_hook.so TASK_NAME=detection /app/main
 *
 * Environment Variables:
 *   TASK_NAME - Task name for phase daemon query (required)
 *   PHASE_HOOK_DEBUG - Enable debug logging (1=on, 0=off)
 *
 * Architecture:
 *   - Hooks clock_nanosleep() using dlsym(RTLD_NEXT)
 *   - Thread-local storage tracks first call per thread
 *   - First call: query phase daemon, sleep until T0, calculate offset
 *   - Subsequent calls: apply stored offset to TIMER_ABSTIME requests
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

#include "phase_daemon_client.h"

// Thread-local storage: track whether phase alignment has been performed
static __thread bool phase_aligned = false;

// Thread-local storage: store calculated offset for subsequent calls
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
 * On first TIMER_ABSTIME call (per thread):
 *   1. Query phase daemon for T0
 *   2. Sleep until T0 (phase alignment)
 *   3. Calculate offset = T0 - original_request
 *   4. Store offset for subsequent calls
 *
 * On subsequent TIMER_ABSTIME calls:
 *   - Apply stored offset to maintain phase alignment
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

        // Query phase daemon for the phase-aligned absolute release time.
        phase_alignment_result_t result;
        if (phase_daemon_query(task_name, NULL, &result) != 0) {
            CRITICAL_LOG("WARNING: Failed to query phase daemon, skipping alignment\n");
            goto call_original;
        }

        // Calculate offset = T0 - original_request
        if (request != NULL) {
            stored_offset_ns = phase_time_diff_ns(&result.t0, request);

            DEBUG_LOG("Calculated offset (T0 - request): %ld ns\n", stored_offset_ns);
            DEBUG_LOG("  Original request: %ld.%09ld\n", request->tv_sec, request->tv_nsec);
            DEBUG_LOG("  T0 from daemon:   %ld.%09ld\n", result.t0.tv_sec, result.t0.tv_nsec);
        }

        // Sleep until T0 using original clock_nanosleep (bypass hook to avoid recursion)
        DEBUG_LOG("Phase alignment: sleeping until T0=%ld.%09ld\n",
                result.t0.tv_sec, result.t0.tv_nsec);

        int ret = original_clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &result.t0, NULL);
        if (ret != 0) {
            if (ret == EINTR) {
                DEBUG_LOG("WARNING: Phase alignment interrupted\n");
            } else {
                CRITICAL_LOG("WARNING: Phase alignment sleep failed: %s\n", strerror(ret));
            }
        } else {
            DEBUG_LOG("Phase alignment complete\n");
        }

        // Return after first alignment (don't call original again)
        return ret;
    }

call_original:
    // Apply stored offset for TIMER_ABSTIME calls (after first alignment)
    if (phase_aligned && (flags & TIMER_ABSTIME) && stored_offset_ns != 0 && request != NULL) {
        struct timespec adjusted_request;
        phase_time_add_ns(request, stored_offset_ns, &adjusted_request);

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
