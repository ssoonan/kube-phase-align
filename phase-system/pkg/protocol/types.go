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

package protocol

import "fmt"

const (
	// UDS socket path for phase daemon communication
	PhaseDaemonSocket = "/dev/shm/rtacc/phase-daemon.sock"

	// Request and response sizes (bytes)
	RequestSize  = 32 // Task name (null-terminated string)
	ResponseSize = 32 // tv_sec (8) + tv_nsec (8) + status (4) + reserved (4) + phase (8)

	// Status codes
	StatusSuccess = 0
	StatusError   = -1
)

// PhaseDaemonRequest represents the request sent to phase daemon
// Size: 32 bytes
type PhaseDaemonRequest struct {
	TaskName [32]byte // Task name (null-terminated)
}

// NewPhaseDaemonRequest creates a new request with the given task name
func NewPhaseDaemonRequest(taskName string) *PhaseDaemonRequest {
	req := &PhaseDaemonRequest{}
	copy(req.TaskName[:], taskName)
	// Null-terminate if taskName is shorter than 32 bytes
	if len(taskName) < 32 {
		req.TaskName[len(taskName)] = 0
	}
	return req
}

// GetTaskName returns the task name from the request
func (r *PhaseDaemonRequest) GetTaskName() string {
	// Find null terminator
	for i, b := range r.TaskName {
		if b == 0 {
			return string(r.TaskName[:i])
		}
	}
	return string(r.TaskName[:])
}

// PhaseDaemonResponse represents the response from phase daemon
// Size: 32 bytes
type PhaseDaemonResponse struct {
	TvSec    uint64 // Absolute time (seconds) 8bytes
	TvNsec   uint64 // Absolute time (nanoseconds, 0-999999999) 8bytes
	Status   int32  // 0=success, -1=error 4bytes
	Reserved uint32 // Alignment padding 4bytes
	Phase    uint64 // Phase offset in nanoseconds 8bytes
}

// NewPhaseDaemonResponse creates a new successful response with phase offset
func NewPhaseDaemonResponse(tvSec, tvNsec, phaseNs uint64) *PhaseDaemonResponse {
	return &PhaseDaemonResponse{
		TvSec:    tvSec,
		TvNsec:   tvNsec,
		Status:   StatusSuccess,
		Reserved: 0,
		Phase:    phaseNs,
	}
}

// NewPhaseDaemonErrorResponse creates a new error response
func NewPhaseDaemonErrorResponse() *PhaseDaemonResponse {
	return &PhaseDaemonResponse{
		TvSec:    0,
		TvNsec:   0,
		Status:   StatusError,
		Reserved: 0,
	}
}

// IsSuccess returns true if the response indicates success
func (r *PhaseDaemonResponse) IsSuccess() bool {
	return r.Status == StatusSuccess
}

// String returns a string representation of the response
func (r *PhaseDaemonResponse) String() string {
	if r.IsSuccess() {
		return fmt.Sprintf("Success: T0=%d.%09d, Phase=%d ns", r.TvSec, r.TvNsec, r.Phase)
	}
	return "Error: Phase daemon returned error status"
}
