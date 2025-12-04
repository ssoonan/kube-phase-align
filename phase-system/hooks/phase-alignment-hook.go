/*
Copyright 2025.

Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
*/

package main

import (
	"encoding/binary"
	"fmt"
	"net"
	"os"
	"strconv"
	"time"

	"golang.org/x/sys/unix"
)

const (
	// Phase daemon socket path (must match phase daemon configuration)
	PHASE_DAEMON_SOCKET = "/dev/shm/rtacc/phase-daemon.sock"

	// Protocol sizes (must match phase daemon protocol)
	REQUEST_SIZE  = 32 // TaskName [32]byte
	RESPONSE_SIZE = 24 // TvSec(8) + TvNsec(8) + Status(4) + Reserved(4)

	// Default task initialization latency (microseconds)
	DEFAULT_EPSILON_T_US = 500
)

// PhaseDaemonRequest represents the request sent to phase daemon
type PhaseDaemonRequest struct {
	TaskName [32]byte // Task name (null-terminated)
}

// PhaseDaemonResponse represents the response from phase daemon
type PhaseDaemonResponse struct {
	TvSec    uint64 // Absolute time (seconds)
	TvNsec   uint64 // Absolute time (nanoseconds, 0-999999999)
	Status   int32  // 0=success, -1=error
	Reserved uint32 // Alignment padding
}

func main() {
	// 1. Get task name from environment (injected by NRI plugin)
	taskName := os.Getenv("TASK_NAME")
	if taskName == "" {
		fmt.Fprintf(os.Stderr, "[Phase Hook] ERROR: TASK_NAME environment variable not set\n")
		os.Exit(1)
	}
	if taskName == "phase-daemon" {
		fmt.Fprintf(os.Stderr, "[Phase Hook] DEBUG: Phase Daemon doesn't need to call itself\n")
		os.Exit(1)
	}

	fmt.Printf("[Phase Hook] Starting phase alignment for task: %s\n", taskName)

	// 2. Query phase daemon for T0 (target activation time)
	t0Sec, t0Nsec, err := queryPhaseDaemon(taskName)
	if err != nil {
		fmt.Fprintf(os.Stderr, "[Phase Hook] ERROR: Phase daemon query failed: %v\n", err)
		os.Exit(1)
	}

	fmt.Printf("[Phase Hook] Received T0 from phase daemon: %d.%09d (sec.nsec)\n", t0Sec, t0Nsec)

	// 3. Get epsilon_t (task initialization latency)
	epsilonUs := getTaskInitLatency()
	fmt.Printf("[Phase Hook] Task init latency (epsilon_t): %d microseconds\n", epsilonUs)

	// 4. Calculate sleep target: T0 - epsilon_t
	targetSec, targetNsec := subtractMicroseconds(t0Sec, t0Nsec, epsilonUs)

	if targetSec == 0 && targetNsec == 0 {
		fmt.Fprintf(os.Stderr, "[Phase Hook] WARNING: Target time is in the past, skipping sleep\n")
		os.Exit(0)
	}

	fmt.Printf("[Phase Hook] Sleeping until: %d.%09d (T0 - epsilon_t)\n", targetSec, targetNsec)

	// 5. Sleep until target time (absolute time, CLOCK_MONOTONIC)
	ts := unix.Timespec{Sec: int64(targetSec), Nsec: int64(targetNsec)}
	if err := unix.ClockNanosleep(unix.CLOCK_MONOTONIC, unix.TIMER_ABSTIME, &ts, nil); err != nil {
		fmt.Fprintf(os.Stderr, "[Phase Hook] ERROR: clock_nanosleep failed: %v\n", err)
		os.Exit(1)
	}

	// 6. Wake up - container will now start and initialize for epsilon_t
	fmt.Printf("[Phase Hook] Phase alignment complete for task %s (T0=%d.%09d)\n",
		taskName, t0Sec, t0Nsec)

	// Exit successfully - runc will continue with execve
	os.Exit(0)
}

// queryPhaseDaemon connects to phase daemon via UDS and requests T0
func queryPhaseDaemon(taskName string) (uint64, uint64, error) {
	// Connect to UDS socket
	conn, err := net.Dial("unix", PHASE_DAEMON_SOCKET)
	if err != nil {
		return 0, 0, fmt.Errorf("failed to connect to %s: %v", PHASE_DAEMON_SOCKET, err)
	}
	defer conn.Close()

	// Set timeout for socket operations (5 seconds)
	deadline := time.Now().Add(5 * time.Second)
	conn.SetDeadline(deadline)

	// Prepare request
	var req PhaseDaemonRequest
	copy(req.TaskName[:], taskName)
	// Null-terminate if taskName is shorter than 32 bytes
	if len(taskName) < 32 {
		req.TaskName[len(taskName)] = 0
	}

	// Send request (32 bytes)
	if _, err := conn.Write(req.TaskName[:]); err != nil {
		return 0, 0, fmt.Errorf("failed to send request: %v", err)
	}

	// Receive response (24 bytes)
	buf := make([]byte, RESPONSE_SIZE)
	n, err := conn.Read(buf)
	if err != nil {
		return 0, 0, fmt.Errorf("failed to receive response: %v", err)
	}

	if n != RESPONSE_SIZE {
		return 0, 0, fmt.Errorf("invalid response size: got %d bytes, expected %d", n, RESPONSE_SIZE)
	}

	// Parse response (little-endian format, same as phase daemon)
	tvSec := binary.LittleEndian.Uint64(buf[0:8])
	tvNsec := binary.LittleEndian.Uint64(buf[8:16])
	status := int32(binary.LittleEndian.Uint32(buf[16:20]))

	if status != 0 {
		return 0, 0, fmt.Errorf("daemon returned error status: %d", status)
	}

	// Sanity check: nsec must be < 1e9
	if tvNsec >= 1e9 {
		return 0, 0, fmt.Errorf("invalid nsec value: %d (must be < 1e9)", tvNsec)
	}

	return tvSec, tvNsec, nil
}

// getTaskInitLatency reads epsilon_t from environment or uses default
func getTaskInitLatency() int64 {
	// Read from environment variable (in microseconds)
	envVal := os.Getenv("TASK_INIT_LATENCY_US")
	if envVal != "" {
		if val, err := strconv.ParseInt(envVal, 10, 64); err == nil && val > 0 {
			return val
		}
		fmt.Fprintf(os.Stderr, "[Phase Hook] WARNING: Invalid TASK_INIT_LATENCY_US=%s, using default %d\n",
			envVal, DEFAULT_EPSILON_T_US)
	}

	// Fallback: default value (500 microseconds)
	return DEFAULT_EPSILON_T_US
}

// subtractMicroseconds subtracts microseconds from a timespec
// Returns (sec, nsec) or (0, 0) if result is negative
func subtractMicroseconds(sec, nsec uint64, us int64) (uint64, uint64) {
	// Convert to total nanoseconds
	totalNs := int64(sec)*1e9 + int64(nsec)

	// Subtract epsilon_t (convert us to ns)
	totalNs -= us * 1000

	// Handle negative case (target time is in the past)
	if totalNs < 0 {
		return 0, 0
	}

	// Convert back to sec/nsec
	newSec := uint64(totalNs / 1e9)
	newNsec := uint64(totalNs % 1e9)

	return newSec, newNsec
}
