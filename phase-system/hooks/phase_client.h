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

/**
 * Query phase daemon for T0 (target activation time)
 *
 * @param task_name Task name to query (e.g., "detection")
 * @param t0 Output timespec for T0 (absolute time, CLOCK_MONOTONIC)
 * @return 0 on success, -1 on failure
 *
 * Implementation:
 * - Connects to phase daemon via Unix domain socket
 * - Sends task name in binary protocol
 * - Receives T0 (sec, nsec) response
 * - Retries up to 3 times with 100ms delay on failure
 */
int query_phase_daemon(const char *task_name, struct timespec *t0);

#endif /* PHASE_CLIENT_H */
