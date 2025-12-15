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
        fprintf(stderr, "[PhaseHook] FATAL: dlsym(clock_nanosleep) failed: %s\n", dlerror());
        exit(1);
    }
    fprintf(stderr, "[PhaseHook] Initialized: original clock_nanosleep found\n");
}

/**
 * Hooked clock_nanosleep - intercepts all calls to clock_nanosleep()
 *
 * On first call (per thread):
 *   1. Query phase daemon for T0
 *   2. Sleep until T0 using TIMER_ABSTIME
 *   3. Mark phase_aligned = true
 *   4. Call original clock_nanosleep
 *
 * On subsequent calls:
 *   - Direct passthrough to original function
 */
int clock_nanosleep(clockid_t clock_id, int flags,
                   const struct timespec *request,
                   struct timespec *remain) {
    // Lazy initialization of original function pointer
    pthread_once(&init_once, init_original_function);

    // Phase alignment logic (only on first call)
    if (!phase_aligned) {
        phase_aligned = true;

        // Get task name from environment variable
        const char *task_name = getenv("TASK_NAME");
        if (!task_name) {
            fprintf(stderr, "[PhaseHook] WARNING: TASK_NAME not set, skipping phase alignment\n");
            goto call_original;
        }

        fprintf(stderr, "[PhaseHook] First clock_nanosleep() call detected for task: %s\n", task_name);

        // Query phase daemon for T0 (target activation time)
        struct timespec t0;
        if (query_phase_daemon(task_name, &t0) != 0) {
            fprintf(stderr, "[PhaseHook] WARNING: Failed to query phase daemon, skipping alignment\n");
            goto call_original;
        }

        fprintf(stderr, "[PhaseHook] Phase alignment: sleeping until T0=%ld.%09ld\n",
                t0.tv_sec, t0.tv_nsec);

        // Sleep until T0 using absolute time (CLOCK_MONOTONIC)
        int ret = original_clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t0, NULL);
        if (ret != 0) {
            if (ret == EINTR) {
                fprintf(stderr, "[PhaseHook] WARNING: Phase alignment interrupted\n");
            } else {
                fprintf(stderr, "[PhaseHook] WARNING: Phase alignment sleep failed: %s\n", strerror(ret));
            }
        } else {
            fprintf(stderr, "[PhaseHook] Phase alignment complete\n");
        }
    }

call_original:
    // Call original clock_nanosleep with original parameters
    return original_clock_nanosleep(clock_id, flags, request, remain);
}
