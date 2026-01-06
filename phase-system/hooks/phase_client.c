/*
 * Phase Client - Shared phase daemon communication logic
 *
 * Extracted from phase-wrapper.c for reuse in LD_PRELOAD hook.
 */

#define _GNU_SOURCE
#include "phase_client.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/un.h>

// Phase daemon socket path (can be overridden by PHASE_DAEMON_SOCKET env var)
#define PHASE_DAEMON_SOCKET_DEFAULT "/dev/shm/rtacc/phase-daemon.sock"

// Retry configuration
#define MAX_RETRIES 3
#define RETRY_DELAY_MS 100

// Protocol structures (must match phase daemon and Go implementation)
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
 * Query phase daemon for T0 (target activation time) and phase offset
 */
int query_phase_daemon(const char *task_name, struct timespec *t0, uint64_t *phase_offset_ns) {
    if (!task_name || !t0) {
        CRITICAL_LOG("Invalid parameters\n");
        return -1;
    }

    // Get socket path from environment or use default
    const char *socket_path = getenv("PHASE_DAEMON_SOCKET");
    if (!socket_path || socket_path[0] == '\0') {
        socket_path = PHASE_DAEMON_SOCKET_DEFAULT;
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

        // Success: populate timespec
        t0->tv_sec = (time_t)response.tv_sec;
        t0->tv_nsec = (long)response.tv_nsec;

        // Extract phase offset if requested
        if (phase_offset_ns) {
            *phase_offset_ns = response.phase;
        }

        DEBUG_LOG("Received T0 from daemon: %ld.%09ld, Phase offset: %lu ns\n",
                t0->tv_sec, t0->tv_nsec, response.phase);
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
