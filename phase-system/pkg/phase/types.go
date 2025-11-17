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

package phase

// TaskSpec represents a task in the real-time system
// This is the internal representation used for phase calculation (not a CRD).
// It mirrors RealtimeSpec from api/v1 but is used for internal calculations.
// The separation allows CRD serialization concerns to remain in api/v1.
type TaskSpec struct {
	Name         string    // task identifier
	Period       int       // milliseconds (converted from int32)
	WCET         float64   // milliseconds
	WCRT         *float64  // milliseconds (optional, can be nil)
	Dependencies []string  // task names that must complete before this task
	Priority     *int32    // task priority (optional, can be nil)
}

// Chain represents a parsed task chain with execution order
type Chain struct {
	ID    int
	Tasks []*TaskSpec
	Order []string // Task execution order (topologically sorted)
}
