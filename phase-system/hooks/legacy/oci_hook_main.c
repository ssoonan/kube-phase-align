/*
 * LEGACY COMPARISON: OCI startContainer hook
 *
 * Retained to reproduce the paper's container-level hook comparison. It runs
 * before task initialization and therefore cannot remove the remaining
 * non-deterministic preparation latency. It is not the proposed mechanism.
 * It performs phase alignment by:
 *   1. Reading TASK_NAME from environment
 *   2. Querying phase daemon for T0
 *   3. Sleeping until T0 (blocking container start)
 *   4. Exporting PHASE_OFFSET_NS for container (optional)
 *
 * Usage:
 *   phase-alignment-hook
 *
 * Environment Variables (required):
 *   TASK_NAME - Task name for phase daemon query
 *
 * Environment Variables (optional):
 *   PHASE_DAEMON_SOCKET - Custom socket path
 *   PHASE_HOOK_DEBUG - Enable debug logging (1=on)
 *
 * Return codes:
 *   0 - Success (phase alignment complete)
 *   1 - Error (TASK_NAME missing, daemon query failed, etc.)
 *
 * OCI Runtime Integration:
 *   This binary is injected via NRI plugin as a startContainer hook.
 *   The hook runs after container creation but before the main process starts.
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "phase_daemon_client.h"

int main(int argc, char *argv[]) {
    (void)argc;  // Unused
    (void)argv;  // Unused

    fprintf(stderr, "[OCIHook] Starting phase alignment hook\n");

    // 1. Get task name from environment
    const char *task_name = getenv("TASK_NAME");
    if (!task_name || task_name[0] == '\0') {
        fprintf(stderr, "[OCIHook] ERROR: TASK_NAME environment variable not set\n");
        fprintf(stderr, "[OCIHook] Usage: TASK_NAME=<task_name> %s\n",
                argv[0] ? argv[0] : "phase-alignment-hook");
        return 1;
    }

    fprintf(stderr, "[OCIHook] Task name: %s\n", task_name);

    // 2. Get socket path (optional)
    const char *socket_path = getenv("PHASE_DAEMON_SOCKET");
    if (socket_path && socket_path[0] != '\0') {
        fprintf(stderr, "[OCIHook] Using custom socket path: %s\n", socket_path);
    } else {
        fprintf(stderr, "[OCIHook] Using default socket path\n");
    }

    // 3. Query phase daemon for T0 and phase offset
    phase_alignment_result_t result;
    if (phase_daemon_query(task_name, socket_path, &result) != 0) {
        fprintf(stderr, "[OCIHook] ERROR: Failed to query phase daemon for task %s\n", task_name);
        fprintf(stderr, "[OCIHook] Make sure phase-daemon is running and accessible\n");
        return 1;
    }

    fprintf(stderr, "[OCIHook] Received T0: %ld.%09ld (phase offset: %lu ns)\n",
            result.t0.tv_sec, result.t0.tv_nsec, result.phase_offset_ns);

    // 4. Wait until T0 (blocks container start)
    fprintf(stderr, "[OCIHook] Sleeping until T0...\n");

    // Use clock_nanosleep directly (no hook interception in standalone binary)
    int ret = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &result.t0, NULL);
    if (ret != 0) {
        fprintf(stderr, "[OCIHook] ERROR: Failed to wait until T0: %s\n", strerror(ret));
        return 1;
    }

    fprintf(stderr, "[OCIHook] Phase alignment complete - container will start now\n");

    // 5. (Optional) Export phase offset as environment variable
    // The container can read this to know the applied phase offset
    char offset_str[32];
    snprintf(offset_str, sizeof(offset_str), "%lu", result.phase_offset_ns);
    setenv("PHASE_OFFSET_NS", offset_str, 1);

    fprintf(stderr, "[OCIHook] Exported PHASE_OFFSET_NS=%s\n", offset_str);

    return 0;
}
