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

package controller

import (
	"context"
	"fmt"
	"strconv"

	corev1 "k8s.io/api/core/v1"
	apierrors "k8s.io/apimachinery/pkg/api/errors"
	"k8s.io/apimachinery/pkg/api/meta"
	metav1 "k8s.io/apimachinery/pkg/apis/meta/v1"
	"k8s.io/apimachinery/pkg/runtime"
	"k8s.io/apimachinery/pkg/types"
	ctrl "sigs.k8s.io/controller-runtime"
	"sigs.k8s.io/controller-runtime/pkg/client"
	logf "sigs.k8s.io/controller-runtime/pkg/log"

	phasesystemv1 "github.com/SNU-RTOS/RTACC/api/v1"
	"github.com/SNU-RTOS/RTACC/pkg/phase"
)

// RealtimeReconciler reconciles a Realtime object
type RealtimeReconciler struct {
	client.Client
	Scheme *runtime.Scheme
}

// +kubebuilder:rbac:groups=phase-system.snu-rtos,resources=realtimes,verbs=get;list;watch;create;update;patch;delete
// +kubebuilder:rbac:groups=phase-system.snu-rtos,resources=realtimes/status,verbs=get;update;patch
// +kubebuilder:rbac:groups=phase-system.snu-rtos,resources=realtimes/finalizers,verbs=update
// +kubebuilder:rbac:groups="",resources=configmaps,verbs=get;list;watch;create;update;patch;delete

// Reconcile implements the reconciliation loop for Realtime CRDs.
// It performs the following steps:
// 1. Loads the triggering Realtime CRD
// 2. Collects all Realtime CRDs to build the full task graph
// 3. Converts Realtime CRDs to TaskSpec array
// 4. Validates the DAG (checks for circular dependencies)
// 5. Calculates phase offsets using PhaseCalculator
// 6. Creates/updates ConfigMap "phase-offsets" with results
// 7. Updates the Realtime status with calculated phase offset and conditions
func (r *RealtimeReconciler) Reconcile(ctx context.Context, req ctrl.Request) (ctrl.Result, error) {
	log := logf.FromContext(ctx)

	// Step 1: Load the triggering Realtime CRD
	realtime := &phasesystemv1.Realtime{}
	if err := r.Get(ctx, req.NamespacedName, realtime); err != nil {
		if apierrors.IsNotFound(err) {
			log.V(1).Info("Realtime CRD not found, likely deleted")
			return ctrl.Result{}, nil
		}
		log.Error(err, "Failed to get Realtime CRD")
		return ctrl.Result{}, err
	}

	// Step 2: Collect all Realtime CRDs in the same namespace
	realtimeList := &phasesystemv1.RealtimeList{}
	if err := r.List(ctx, realtimeList, client.InNamespace(req.Namespace)); err != nil {
		log.Error(err, "Failed to list Realtime CRDs")
		meta.SetStatusCondition(&realtime.Status.Conditions, metav1.Condition{
			Type:               "OffsetCalculated",
			Status:             metav1.ConditionFalse,
			ObservedGeneration: realtime.Generation,
			Reason:             "ListFailed",
			Message:            fmt.Sprintf("Failed to list Realtime CRDs: %v", err),
		})
		realtime.Status.Phase = "Failed"
		_ = r.Status().Update(ctx, realtime)
		return ctrl.Result{}, err
	}

	// Step 3: Convert Realtime CRDs to TaskSpec array
	taskSpecs := r.convertToTaskSpecs(realtimeList.Items)
	if len(taskSpecs) == 0 {
		log.V(1).Info("No task specifications found")
		realtime.Status.Phase = "Complete"
		realtime.Status.PhaseOffsetMicros = 0
		meta.SetStatusCondition(&realtime.Status.Conditions, metav1.Condition{
			Type:               "OffsetCalculated",
			Status:             metav1.ConditionTrue,
			ObservedGeneration: realtime.Generation,
			Reason:             "NoTasksFound",
			Message:            "No task specifications to calculate",
		})
		_ = r.Status().Update(ctx, realtime)
		return ctrl.Result{}, nil
	}

	// Step 4: Validate DAG
	calculator := &phase.PhaseCalculator{}
	if err := calculator.ValidateDAG(taskSpecs); err != nil {
		log.Error(err, "DAG validation failed")
		meta.SetStatusCondition(&realtime.Status.Conditions, metav1.Condition{
			Type:               "OffsetCalculated",
			Status:             metav1.ConditionFalse,
			ObservedGeneration: realtime.Generation,
			Reason:             "DAGValidationFailed",
			Message:            fmt.Sprintf("DAG validation failed: %v", err),
		})
		realtime.Status.Phase = "Failed"
		_ = r.Status().Update(ctx, realtime)
		return ctrl.Result{}, nil
	}

	// Step 5: Calculate phase offsets
	realtime.Status.Phase = "Calculating"
	_ = r.Status().Update(ctx, realtime)

	phaseOffsets, err := calculator.CalculatePhases(taskSpecs)
	if err != nil {
		log.Error(err, "Failed to calculate phase offsets")
		meta.SetStatusCondition(&realtime.Status.Conditions, metav1.Condition{
			Type:               "OffsetCalculated",
			Status:             metav1.ConditionFalse,
			ObservedGeneration: realtime.Generation,
			Reason:             "CalculationFailed",
			Message:            fmt.Sprintf("Phase calculation failed: %v", err),
		})
		realtime.Status.Phase = "Failed"
		_ = r.Status().Update(ctx, realtime)
		return ctrl.Result{}, nil
	}

	// Step 6: Create/update ConfigMap with phase offsets
	configMap := &corev1.ConfigMap{}
	configMapName := types.NamespacedName{
		Name:      "phase-offsets",
		Namespace: req.Namespace,
	}

	err = r.Get(ctx, configMapName, configMap)
	if err != nil && !apierrors.IsNotFound(err) {
		log.Error(err, "Failed to get ConfigMap")
		meta.SetStatusCondition(&realtime.Status.Conditions, metav1.Condition{
			Type:               "OffsetCalculated",
			Status:             metav1.ConditionFalse,
			ObservedGeneration: realtime.Generation,
			Reason:             "ConfigMapGetFailed",
			Message:            fmt.Sprintf("Failed to get ConfigMap: %v", err),
		})
		realtime.Status.Phase = "Failed"
		_ = r.Status().Update(ctx, realtime)
		return ctrl.Result{}, err
	}

	// Create new ConfigMap if it doesn't exist
	if apierrors.IsNotFound(err) {
		configMap = &corev1.ConfigMap{
			ObjectMeta: metav1.ObjectMeta{
				Name:      "phase-offsets",
				Namespace: req.Namespace,
			},
			Data: r.convertOffsetsToConfigMap(phaseOffsets, taskSpecs),
		}
		if err := r.Create(ctx, configMap); err != nil {
			log.Error(err, "Failed to create ConfigMap")
			meta.SetStatusCondition(&realtime.Status.Conditions, metav1.Condition{
				Type:               "OffsetCalculated",
				Status:             metav1.ConditionFalse,
				ObservedGeneration: realtime.Generation,
				Reason:             "ConfigMapCreateFailed",
				Message:            fmt.Sprintf("Failed to create ConfigMap: %v", err),
			})
			realtime.Status.Phase = "Failed"
			_ = r.Status().Update(ctx, realtime)
			return ctrl.Result{}, err
		}
		log.Info("Created ConfigMap", "name", "phase-offsets")
	} else {
		// Update existing ConfigMap
		configMap.Data = r.convertOffsetsToConfigMap(phaseOffsets, taskSpecs)
		if err := r.Update(ctx, configMap); err != nil {
			log.Error(err, "Failed to update ConfigMap")
			meta.SetStatusCondition(&realtime.Status.Conditions, metav1.Condition{
				Type:               "OffsetCalculated",
				Status:             metav1.ConditionFalse,
				ObservedGeneration: realtime.Generation,
				Reason:             "ConfigMapUpdateFailed",
				Message:            fmt.Sprintf("Failed to update ConfigMap: %v", err),
			})
			realtime.Status.Phase = "Failed"
			_ = r.Status().Update(ctx, realtime)
			return ctrl.Result{}, err
		}
		log.Info("Updated ConfigMap", "name", "phase-offsets")
	}

	// Step 7: Update Realtime status
	if offset, exists := phaseOffsets[realtime.Spec.TaskName]; exists {
		realtime.Status.PhaseOffsetMicros = int64(offset)
	} else {
		realtime.Status.PhaseOffsetMicros = 0
	}

	now := metav1.Now()
	realtime.Status.LastCalculationTime = &now
	realtime.Status.Phase = "Complete"
	meta.SetStatusCondition(&realtime.Status.Conditions, metav1.Condition{
		Type:               "OffsetCalculated",
		Status:             metav1.ConditionTrue,
		ObservedGeneration: realtime.Generation,
		Reason:             "CalculationSucceeded",
		Message:            fmt.Sprintf("Phase offset calculated: %d microseconds", realtime.Status.PhaseOffsetMicros),
	})

	if err := r.Status().Update(ctx, realtime); err != nil {
		log.Error(err, "Failed to update Realtime status")
		return ctrl.Result{}, err
	}

	log.Info("Reconciliation completed", "task", realtime.Spec.TaskName, "phaseOffset", realtime.Status.PhaseOffsetMicros)
	return ctrl.Result{}, nil
}

// convertToTaskSpecs converts a list of Realtime CRDs to TaskSpec array.
// This converts from CRD representation (api/v1) to internal calculation representation (pkg/phase).
// The conversion preserves all field values including optional pointers.
func (r *RealtimeReconciler) convertToTaskSpecs(realtimes []phasesystemv1.Realtime) []*phase.TaskSpec {
	taskSpecs := make([]*phase.TaskSpec, 0, len(realtimes))

	for i := range realtimes {
		realtime := &realtimes[i]
		taskSpec := &phase.TaskSpec{
			Name:         realtime.Spec.TaskName,
			Period:       int(realtime.Spec.Period), // Convert int32 to int
			WCET:         realtime.Spec.WCET,
			Dependencies: realtime.Spec.Dependencies,
			WCRT:         realtime.Spec.WCRT,     // Direct assignment (may be nil)
			Priority:     realtime.Spec.Priority, // Direct assignment (may be nil)
		}

		taskSpecs = append(taskSpecs, taskSpec)
	}

	return taskSpecs
}

// convertOffsetsToConfigMap converts phase offsets and task specs to ConfigMap data
// ConfigMap structure:
// - task_name.phase: "offset_in_microseconds" (e.g., "detection.phase": "42000")
// - task_name.period: "period_in_ms" (e.g., "detection.period": "200")
func (r *RealtimeReconciler) convertOffsetsToConfigMap(phaseOffsets map[string]int, taskSpecs []*phase.TaskSpec) map[string]string {
	data := make(map[string]string)

	// Add phase offsets
	for taskName, offset := range phaseOffsets {
		phaseKey := fmt.Sprintf("%s.phase", taskName)
		data[phaseKey] = strconv.Itoa(offset)
	}

	// Add task periods (used by daemon for T0 calculation)
	for _, taskSpec := range taskSpecs {
		periodKey := fmt.Sprintf("%s.period", taskSpec.Name)
		data[periodKey] = strconv.Itoa(taskSpec.Period)
	}

	return data
}

// SetupWithManager sets up the controller with the Manager.
func (r *RealtimeReconciler) SetupWithManager(mgr ctrl.Manager) error {
	return ctrl.NewControllerManagedBy(mgr).
		For(&phasesystemv1.Realtime{}).
		Owns(&corev1.ConfigMap{}).
		Named("realtime").
		Complete(r)
}
