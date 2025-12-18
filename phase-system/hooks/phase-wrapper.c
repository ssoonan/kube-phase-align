/*
 * Phase Wrapper - Container Process Wrapper for Phase Alignment
 *
 * This wrapper is injected into container process.args by NRI plugin.
 * It performs phase alignment by querying the phase daemon, then
 * replaces itself with the original process using execv().
 *
 * Usage: phase-wrapper <task_name> <binary> [args...]
 *   Example: phase-wrapper detection /app/main /app/config/tasks/detection.yaml
 *
 * Protocol: Compatible with phase-system/queryPhaseDaemon.cpp
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <time.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/un.h>

// Phase daemon socket path (must match daemon configuration)
#define PHASE_DAEMON_SOCKET "/dev/shm/rtacc/phase-daemon.sock"

// Retry configuration (same as C++ queryPhaseDaemon)
#define MAX_RETRIES 3
#define RETRY_DELAY_MS 100

// Protocol structures (must match phase daemon and C++ implementation)
#pragma pack(push, 1)
struct PhaseDaemonRequest {
    char task_name[32];  // Task name (null-terminated)
};

struct PhaseDaemonResponse {
    uint64_t tv_sec;    // Absolute time (seconds)
    uint64_t tv_nsec;   // Absolute time (nanoseconds, 0-999999999)
    int32_t status;     // 0=success, -1=error
    uint32_t reserved;  // Alignment padding
};
#pragma pack(pop)

/**
 * Query phase daemon for T0 (target activation time)
 *
 * @param task_name Task name to query (e.g., "detection")
 * @param t0 Output timespec for T0 (absolute time, CLOCK_MONOTONIC)
 * @return 0 on success, -1 on failure
 *
 * Implementation based on phase-system/queryPhaseDaemon.cpp
 * - Retry logic: 3 attempts with 100ms delay
 * - Uses Unix domain socket (SOCK_STREAM)
 * - Binary protocol with packed structs
 */
int query_phase_daemon(const char *task_name, struct timespec *t0) {
    if (!task_name || !t0) {
        fprintf(stderr, "[Phase Wrapper] Invalid parameters\n");
        return -1;
    }

    for (int attempt = 0; attempt < MAX_RETRIES; attempt++) {
        // Create Unix domain socket
        int sock = socket(AF_UNIX, SOCK_STREAM, 0);
        if (sock < 0) {
            fprintf(stderr, "[Phase Wrapper] Failed to create socket: %s\n", strerror(errno));
            goto retry;
        }

        // Setup socket address
        struct sockaddr_un addr;
        memset(&addr, 0, sizeof(addr));
        addr.sun_family = AF_UNIX;
        strncpy(addr.sun_path, PHASE_DAEMON_SOCKET, sizeof(addr.sun_path) - 1);

        // Connect to daemon
        if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
            fprintf(stderr, "[Phase Wrapper] Connection attempt %d/%d failed: %s\n",
                    attempt + 1, MAX_RETRIES, strerror(errno));
            close(sock);
            goto retry;
        }

        fprintf(stderr, "[Phase Wrapper] Connected to phase daemon at %s\n", PHASE_DAEMON_SOCKET);

        // Prepare request
        struct PhaseDaemonRequest request;
        memset(&request, 0, sizeof(request));
        strncpy(request.task_name, task_name, sizeof(request.task_name) - 1);

        // Send request
        if (send(sock, &request, sizeof(request), 0) < 0) {
            fprintf(stderr, "[Phase Wrapper] Failed to send request: %s\n", strerror(errno));
            close(sock);
            goto retry;
        }

        // Receive response
        struct PhaseDaemonResponse response;
        memset(&response, 0, sizeof(response));

        ssize_t bytes_received = recv(sock, &response, sizeof(response), 0);
        close(sock);

        if (bytes_received != sizeof(response)) {
            fprintf(stderr, "[Phase Wrapper] Received incorrect response size: %zd bytes (expected %zu)\n",
                    bytes_received, sizeof(response));
            goto retry;
        }

        // Check response status
        if (response.status != 0) {
            fprintf(stderr, "[Phase Wrapper] Phase daemon returned error status: %d\n", response.status);
            return -1;
        }

        // Sanity check: nsec must be < 1e9
        if (response.tv_nsec >= 1000000000UL) {
            fprintf(stderr, "[Phase Wrapper] Invalid nsec value: %lu (must be < 1e9)\n", response.tv_nsec);
            return -1;
        }

        // Success: populate timespec
        t0->tv_sec = (time_t)response.tv_sec;
        t0->tv_nsec = (long)response.tv_nsec;

        fprintf(stderr, "[Phase Wrapper] Received T0 from daemon: %ld.%09ld\n",
                t0->tv_sec, t0->tv_nsec);
        return 0;

    retry:
        if (attempt < MAX_RETRIES - 1) {
            fprintf(stderr, "[Phase Wrapper] Retrying in %dms...\n", RETRY_DELAY_MS);
            struct timespec sleep_time = {0, RETRY_DELAY_MS * 1000000L};
            nanosleep(&sleep_time, NULL);
        }
    }

    // All retries exhausted
    fprintf(stderr, "[Phase Wrapper] Failed to query phase daemon after %d attempts\n", MAX_RETRIES);
    return -1;
}

int main(int argc, char *argv[]) {
    // 1. Validate arguments
    //    Expected: phase-wrapper <task_name> <binary> [args...]
    //    Example:  phase-wrapper detection /app/main /app/config/tasks/detection.yaml
    if (argc < 3) {
        fprintf(stderr, "Usage: phase-wrapper <task_name> <binary> [args...]\n");
        fprintf(stderr, "  Example: phase-wrapper detection /app/main /app/config/tasks/detection.yaml\n");
        return 1;
    }

    char *task_name = argv[1];        // "detection"
    char *original_binary = argv[2];  // "/app/main"
    char **original_args = &argv[2];  // ["/app/main", "/app/config/tasks/detection.yaml", NULL]

    fprintf(stderr, "[Phase Wrapper] Starting phase alignment\n");
    fprintf(stderr, "[Phase Wrapper]   Task: %s\n", task_name);
    fprintf(stderr, "[Phase Wrapper]   Binary: %s\n", original_binary);

    // 2. Query phase daemon for T0 (target activation time)
    struct timespec t0;
    if (query_phase_daemon(task_name, &t0) != 0) {
        fprintf(stderr, "[Phase Wrapper] ERROR: Failed to query phase daemon\n");
        return 1;
    }

    // 3. Sleep until T0 using absolute time (CLOCK_MONOTONIC)
    fprintf(stderr, "[Phase Wrapper] Sleeping until T0: %ld.%09ld\n", t0.tv_sec, t0.tv_nsec);

    int ret = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t0, NULL);
    if (ret != 0) {
        // Note: If T0 is in the past, clock_nanosleep returns immediately (not an error)
        if (ret == EINTR) {
            fprintf(stderr, "[Phase Wrapper] WARNING: clock_nanosleep interrupted\n");
        } else {
            fprintf(stderr, "[Phase Wrapper] ERROR: clock_nanosleep failed: %s\n", strerror(ret));
            return 1;
        }
    }

    fprintf(stderr, "[Phase Wrapper] Phase alignment complete, executing %s\n", original_binary);

    // 4. Replace current process with original binary
    //    This maintains PID 1 for container lifecycle
    //    Environment variables are automatically inherited
    execv(original_binary, original_args);

    // Only reached if execv fails
    fprintf(stderr, "[Phase Wrapper] FATAL: execv(%s) failed: %s\n",
            original_binary, strerror(errno));
    return 1;
}
