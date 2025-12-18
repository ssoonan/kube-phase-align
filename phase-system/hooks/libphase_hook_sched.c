/*
 * Phase Hook - LD_PRELOAD library for transparent phase alignment
 * Version: sched_setscheduler hooking
 *
 * This library intercepts sched_setscheduler() calls and performs phase alignment
 * on the first invocation. This is more precise than clock_nanosleep hooking because
 * sched_setscheduler is called during task initialization, before any periodic execution.
 *
 * Usage:
 *   LD_PRELOAD=/opt/nri/hooks/libphase_hook.so TASK_NAME=detection /app/main
 *
 * Environment Variables:
 *   TASK_NAME - Task name for phase daemon query (required)
 *
 * Architecture:
 *   - Hooks sched_setscheduler() using dlsym(RTLD_NEXT)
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
#include <sched.h>
#include <unistd.h>

#include "phase_client.h"

// Thread-local storage: track whether phase alignment has been performed
static __thread bool phase_aligned = false;

// Original sched_setscheduler function pointer
typedef int (*sched_setscheduler_fn)(pid_t, int, const struct sched_param *);
static sched_setscheduler_fn original_sched_setscheduler = NULL;

// One-time initialization flag (thread-safe)
static pthread_once_t init_once = PTHREAD_ONCE_INIT;

/**
 * Initialize the original sched_setscheduler function pointer
 * Called exactly once using pthread_once
 */
static void init_original_function(void) {
    original_sched_setscheduler = (sched_setscheduler_fn)dlsym(RTLD_NEXT, "sched_setscheduler");
    if (!original_sched_setscheduler) {
        fprintf(stderr, "[PhaseHook] FATAL: dlsym(sched_setscheduler) failed: %s\n", dlerror());
        exit(1);
    }
    fprintf(stderr, "[PhaseHook] Initialized: original sched_setscheduler found\n");
}

/**
 * Hooked sched_setscheduler - intercepts all calls to sched_setscheduler()
 *
 * On first call (per thread):
 *   1. Call original sched_setscheduler (set RT scheduling first)
 *   2. Query phase daemon for T0
 *   3. Sleep until T0 using TIMER_ABSTIME
 *   4. Mark phase_aligned = true
 *
 * On subsequent calls:
 *   - Direct passthrough to original function
 */
int sched_setscheduler(pid_t pid, int policy, const struct sched_param *param) {
    // Lazy initialization of original function pointer
    pthread_once(&init_once, init_original_function);

    // Call original sched_setscheduler FIRST
    // This is critical: we need RT scheduling before doing phase alignment
    int ret = original_sched_setscheduler(pid, policy, param);
    if (ret != 0) {
        // If sched_setscheduler failed, just return the error
        return ret;
    }

    // Phase alignment logic (only on first call after successful sched_setscheduler)
    if (!phase_aligned) {
        phase_aligned = true;

        // Only perform alignment for realtime policies
        if (policy != SCHED_FIFO && policy != SCHED_RR) {
            fprintf(stderr, "[PhaseHook] Non-RT scheduling policy (%d), skipping phase alignment\n", policy);
            return ret;
        }

        // Get task name from environment variable
        const char *task_name = getenv("TASK_NAME");
        if (!task_name) {
            fprintf(stderr, "[PhaseHook] WARNING: TASK_NAME not set, skipping phase alignment\n");
            return ret;
        }

        fprintf(stderr, "[PhaseHook] First sched_setscheduler() call detected for task: %s\n", task_name);
        fprintf(stderr, "[PhaseHook]   Policy: %s, Priority: %d\n",
                policy == SCHED_FIFO ? "SCHED_FIFO" : "SCHED_RR",
                param->sched_priority);

        // Query phase daemon for T0 (target activation time)
        struct timespec t0;
        if (query_phase_daemon(task_name, &t0) != 0) {
            fprintf(stderr, "[PhaseHook] WARNING: Failed to query phase daemon, skipping alignment\n");
            return ret;
        }

        fprintf(stderr, "[PhaseHook] Phase alignment: sleeping until T0=%ld.%09ld\n",
                t0.tv_sec, t0.tv_nsec);

        // Sleep until T0 using absolute time (CLOCK_MONOTONIC)
        int sleep_ret = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t0, NULL);
        if (sleep_ret != 0) {
            if (sleep_ret == EINTR) {
                fprintf(stderr, "[PhaseHook] WARNING: Phase alignment interrupted\n");
            } else {
                fprintf(stderr, "[PhaseHook] WARNING: Phase alignment sleep failed: %s\n", strerror(sleep_ret));
            }
        } else {
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            fprintf(stderr, "[PhaseHook] Phase alignment complete at %ld.%09ld\n",
                    now.tv_sec, now.tv_nsec);
        }
    }

    return ret;
}
