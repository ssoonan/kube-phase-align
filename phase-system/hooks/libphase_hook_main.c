/*
 * Phase Hook - Main Function Hooking Implementation
 *
 * This LD_PRELOAD library intercepts the main() function entry point
 * to perform phase alignment before any task code runs.
 *
 * Usage:
 *   LD_PRELOAD=./libphase_hook_main.so TASK_NAME=detection ./task-runner config.yaml
 *
 * How it works:
 * 1. Intercept __libc_start_main (the actual entry point before main)
 * 2. Query phase daemon for T0 (already adjusted for init-latency)
 * 3. Sleep until T0 using clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME)
 * 4. Call original main() function
 *
 * Advantages over clock_nanosleep/sched_setscheduler hooks:
 * - Single hook point at startup (no per-call overhead)
 * - Phase alignment happens before TaskRunner initialization
 * - No need to modify system clock calls
 * - Deterministic: task wakes at (T0 - init_latency), initializes, starts at T0
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <dlfcn.h>
#include <stdint.h>
#include <sched.h>

#include "phase_client.h"

// Type definition for __libc_start_main function
typedef int (*libc_start_main_t)(
    int (*main)(int, char **, char **),
    int argc,
    char **argv,
    int (*init)(void),
    void (*fini)(void),
    void (*rtld_fini)(void),
    void *stack_end
);

// Pointer to original __libc_start_main
static libc_start_main_t original_libc_start_main = NULL;

/**
 * Initialize hook: find original __libc_start_main
 */
static void __attribute__((constructor)) init_hook(void) {
    original_libc_start_main = (libc_start_main_t)dlsym(RTLD_NEXT, "__libc_start_main");

    if (!original_libc_start_main) {
        CRITICAL_LOG("Failed to find original __libc_start_main: %s\n", dlerror());
        exit(1);
    }

    DEBUG_LOG("libphase_hook_main initialized successfully\n");
}

/**
 * Wrapper for __libc_start_main that performs phase alignment
 */
static int __libc_start_main_wrapper(
    int (*main)(int, char **, char **),
    int argc,
    char **argv,
    int (*init)(void),
    void (*fini)(void),
    void (*rtld_fini)(void),
    void *stack_end
) {
    // 1. Get task name from environment
    const char *task_name = getenv("TASK_NAME");

    if (task_name && task_name[0] != '\0') {
        DEBUG_LOG("Task name: %s\n", task_name);

        // 2. Query phase daemon for T0
        struct timespec t0;
        uint64_t phase_offset_ns = 0;

        // 3. scheduler syscall for SCHED_FIFO
        struct sched_param param;
        param.sched_priority = 50;
        sched_setscheduler(0, SCHED_FIFO, &param);
        int ret = query_phase_daemon(task_name, &t0, &phase_offset_ns);

        if (ret == 0) {
            DEBUG_LOG("Received T0 from daemon: %ld.%09ld (sec.nsec)\n",
                     t0.tv_sec, t0.tv_nsec);
            DEBUG_LOG("Phase offset: %lu ns (%.3f us)\n",
                     phase_offset_ns, phase_offset_ns / 1000.0);

            // 3. Sleep until T0
            DEBUG_LOG("Sleeping until T0...\n");

            int sleep_ret = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t0, NULL);

            if (sleep_ret != 0) {
                CRITICAL_LOG("clock_nanosleep failed: %d\n", sleep_ret);
            } else {
                DEBUG_LOG("Phase alignment complete, starting main()\n");
            }
        } else {
            CRITICAL_LOG("Failed to get T0 from phase daemon, continuing without alignment\n");
        }
    } else {
        DEBUG_LOG("TASK_NAME not set, skipping phase alignment\n");
    }

    // 4. Call original __libc_start_main (which will call main())
    return original_libc_start_main(main, argc, argv, init, fini, rtld_fini, stack_end);
}

/**
 * Hooked __libc_start_main: entry point for LD_PRELOAD
 */
__attribute__((visibility("default")))
int __libc_start_main(
    int (*main)(int, char **, char **),
    int argc,
    char **argv,
    int (*init)(void),
    void (*fini)(void),
    void (*rtld_fini)(void),
    void *stack_end
) {
    // Ensure original function is loaded
    if (!original_libc_start_main) {
        init_hook();
    }

    // Call wrapper
    return __libc_start_main_wrapper(main, argc, argv, init, fini, rtld_fini, stack_end);
}
