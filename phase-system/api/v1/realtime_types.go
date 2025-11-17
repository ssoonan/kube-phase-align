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

package v1

import (
	metav1 "k8s.io/apimachinery/pkg/apis/meta/v1"
)

// EDIT THIS FILE!  THIS IS SCAFFOLDING FOR YOU TO OWN!
// NOTE: json tags are required.  Any new fields you add must have json tags for the fields to be serialized.

// RealtimeSpec defines the desired state of Realtime
type RealtimeSpec struct {
	// Task name (e.g., "detection", "lidar-grabber", "localization")
	// +kubebuilder:validation:Required
	// +kubebuilder:validation:MinLength=1
	// +kubebuilder:validation:MaxLength=63
	// +kubebuilder:validation:Pattern="^[a-z0-9]([-a-z0-9]*[a-z0-9])?$"
	TaskName string `json:"taskName"`

	// Task execution period in milliseconds
	// +kubebuilder:validation:Required
	// +kubebuilder:validation:Minimum=1
	// +kubebuilder:validation:Maximum=10000
	Period int32 `json:"period"`

	// List of predecessor task names (dependencies)
	// +optional
	// +kubebuilder:validation:MaxItems=10
	Dependencies []string `json:"dependencies,omitempty"`

	// Worst-Case Execution Time in milliseconds
	// +kubebuilder:validation:Required
	// +kubebuilder:validation:Minimum=0.001
	WCET float64 `json:"wcet"`

	// Worst-Case Response Time in milliseconds (optional, for analysis)
	// +optional
	// +kubebuilder:validation:Minimum=0
	WCRT *float64 `json:"wcrt,omitempty"`

	// Task priority (optional, for real-time scheduling)
	// +optional
	// +kubebuilder:validation:Minimum=1
	// +kubebuilder:validation:Maximum=99
	Priority *int32 `json:"priority,omitempty"`
}

// RealtimeStatus defines the observed state of Realtime.
type RealtimeStatus struct {
	// Phase represents the current processing state
	// "Pending" | "Calculating" | "Complete" | "Failed"
	// +kubebuilder:validation:Enum=Pending;Calculating;Complete;Failed
	Phase string `json:"phase,omitempty"`

	// Calculated phase offset in microseconds
	// This is the offset from the hyperperiod boundary where this task should start
	PhaseOffsetMicros int64 `json:"phaseOffsetMicros,omitempty"`

	// LastCalculationTime records when the phase offset was last calculated
	// +optional
	LastCalculationTime *metav1.Time `json:"lastCalculationTime,omitempty"`

	// conditions represent the current state of the Realtime resource.
	// Each condition has a unique type and reflects the status of a specific aspect of the resource.
	//
	// Standard condition types include:
	// - "OffsetCalculated": phase offset calculation succeeded
	// - "OffsetFailed": phase offset calculation failed
	//
	// The status of each condition is one of True, False, or Unknown.
	// +listType=map
	// +listMapKey=type
	// +optional
	Conditions []metav1.Condition `json:"conditions,omitempty"`
}

// +kubebuilder:object:root=true
// +kubebuilder:subresource:status

// Realtime is the Schema for the realtimes API
type Realtime struct {
	metav1.TypeMeta `json:",inline"`

	// metadata is a standard object metadata
	// +optional
	metav1.ObjectMeta `json:"metadata,omitempty,omitzero"`

	// spec defines the desired state of Realtime
	// +required
	Spec RealtimeSpec `json:"spec"`

	// status defines the observed state of Realtime
	// +optional
	Status RealtimeStatus `json:"status,omitempty,omitzero"`
}

// +kubebuilder:object:root=true

// RealtimeList contains a list of Realtime
type RealtimeList struct {
	metav1.TypeMeta `json:",inline"`
	metav1.ListMeta `json:"metadata,omitempty"`
	Items           []Realtime `json:"items"`
}

func init() {
	SchemeBuilder.Register(&Realtime{}, &RealtimeList{})
}
