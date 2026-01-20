/*
 * Phase Core - Common logic for phase alignment
 *
 * Extracted from phase_client.c for reuse across deployment modes.
 */

#define _GNU_SOURCE
#include "phase_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/un.h>

// Phase daemon socket path (can be overridden by PHASE_DAEMON_SOCKET env var)
#define PHASE_DAEMON_SOCKET_DEFAULT "/dev/shm/rtacc/phase-daemon.sock"

// Retry configuration
#define MAX_RETRIES 3
#define RETRY_DELAY_MS 100

// Protocol structures (must match phase daemon Go implementation)
#pragma pack(push, 1)
struct PhaseDaemonRequest {
    char task_name[32];  // Task name (null-terminated)
};

struct PhaseDaemonResponse {
    uint64_t tv_sec;    // Absolute time (seconds)
    uint64_t tv_nsec;   // Absolute time (nanoseconds, 0-999999999)
    int32_t status;     // 0=success, -1=error
    uint32_t reserved;  // Alignment padding
    uint64_t phase;     // Phase offset in nanoseconds
};
#pragma pack(pop)

/**
 * Query phase daemon for T0 and phase offset
 */
int phase_core_query_daemon(const char *task_name,
                            const char *socket_path,
                            phase_alignment_result_t *result) {
    if (!task_name || !result) {
        CRITICAL_LOG("Invalid parameters\n");
        return -1;
    }

    // Get socket path from parameter or environment or use default
    if (!socket_path) {
        socket_path = getenv("PHASE_DAEMON_SOCKET");
        if (!socket_path || socket_path[0] == '\0') {
            socket_path = PHASE_DAEMON_SOCKET_DEFAULT;
        }
    }

    for (int attempt = 0; attempt < MAX_RETRIES; attempt++) {
        // Create Unix domain socket
        int sock = socket(AF_UNIX, SOCK_STREAM, 0);
        if (sock < 0) {
            DEBUG_LOG("Failed to create socket: %s\n", strerror(errno));
            goto retry;
        }

        // Setup socket address
        struct sockaddr_un addr;
        memset(&addr, 0, sizeof(addr));
        addr.sun_family = AF_UNIX;
        strncpy(addr.sun_path, socket_path, sizeof(addr.sun_path) - 1);

        // Connect to daemon
        if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
            DEBUG_LOG("Connection attempt %d/%d failed: %s\n",
                    attempt + 1, MAX_RETRIES, strerror(errno));
            close(sock);
            goto retry;
        }

        DEBUG_LOG("Connected to phase daemon at %s\n", socket_path);

        // Prepare request
        struct PhaseDaemonRequest request;
        memset(&request, 0, sizeof(request));
        strncpy(request.task_name, task_name, sizeof(request.task_name) - 1);

        // Send request
        if (send(sock, &request, sizeof(request), 0) < 0) {
            DEBUG_LOG("Failed to send request: %s\n", strerror(errno));
            close(sock);
            goto retry;
        }

        // Receive response
        struct PhaseDaemonResponse response;
        memset(&response, 0, sizeof(response));

        ssize_t bytes_received = recv(sock, &response, sizeof(response), 0);
        close(sock);

        if (bytes_received != sizeof(response)) {
            DEBUG_LOG("Received incorrect response size: %zd bytes (expected %zu)\n",
                    bytes_received, sizeof(response));
            goto retry;
        }

        // Check response status
        if (response.status != 0) {
            CRITICAL_LOG("Phase daemon returned error status: %d\n", response.status);
            return -1;
        }

        // Sanity check: nsec must be < 1e9
        if (response.tv_nsec >= 1000000000UL) {
            CRITICAL_LOG("Invalid nsec value: %lu (must be < 1e9)\n", response.tv_nsec);
            return -1;
        }

        // Success: populate result
        result->t0.tv_sec = (time_t)response.tv_sec;
        result->t0.tv_nsec = (long)response.tv_nsec;
        result->phase_offset_ns = response.phase;
        result->status = 0;

        DEBUG_LOG("Received T0 from daemon: %ld.%09ld, Phase offset: %lu ns\n",
                result->t0.tv_sec, result->t0.tv_nsec, result->phase_offset_ns);
        return 0;

    retry:
        if (attempt < MAX_RETRIES - 1) {
            DEBUG_LOG("Retrying in %dms...\n", RETRY_DELAY_MS);
            struct timespec sleep_time = {0, RETRY_DELAY_MS * 1000000L};
            nanosleep(&sleep_time, NULL);
        }
    }

    // All retries exhausted
    CRITICAL_LOG("Failed to query phase daemon after %d attempts\n", MAX_RETRIES);
    return -1;
}

/**
 * Wait until T0 (blocking)
 */
int phase_core_wait_until(const struct timespec *t0) {
    if (!t0) {
        CRITICAL_LOG("Invalid timespec\n");
        return -1;
    }

    DEBUG_LOG("Waiting until T0=%ld.%09ld\n", t0->tv_sec, t0->tv_nsec);

    int ret = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, t0, NULL);
    if (ret != 0) {
        if (ret == EINTR) {
            DEBUG_LOG("WARNING: Wait interrupted\n");
        } else {
            CRITICAL_LOG("WARNING: clock_nanosleep failed: %s\n", strerror(ret));
        }
        return -1;
    }

    DEBUG_LOG("Wait complete\n");
    return 0;
}

/**
 * Add nanosecond offset to timespec
 */
void phase_core_add_offset(const struct timespec *base,
                          uint64_t offset_ns,
                          struct timespec *result) {
    if (!base || !result) {
        return;
    }

    // Convert base to nanoseconds
    int64_t base_ns = (int64_t)base->tv_sec * 1000000000L + (int64_t)base->tv_nsec;

    // Add offset
    int64_t result_ns = base_ns + (int64_t)offset_ns;

    // Convert back to timespec
    result->tv_sec = result_ns / 1000000000L;
    result->tv_nsec = result_ns % 1000000000L;

    // Handle negative nanoseconds
    if (result->tv_nsec < 0) {
        result->tv_sec -= 1;
        result->tv_nsec += 1000000000L;
    }
}

/**
 * Calculate timespec difference in nanoseconds
 */
int64_t phase_core_timespec_diff_ns(const struct timespec *t1,
                                    const struct timespec *t0) {
    if (!t1 || !t0) {
        return 0;
    }

    int64_t t1_ns = (int64_t)t1->tv_sec * 1000000000L + (int64_t)t1->tv_nsec;
    int64_t t0_ns = (int64_t)t0->tv_sec * 1000000000L + (int64_t)t0->tv_nsec;

    return t1_ns - t0_ns;
}
