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

import (
	"fmt"
	"math"
)

// PhaseCalculator implements optimal phase offset calculation
// based on reverse chain traversal from the actual sink task(s) in the DAG.
// A sink task is defined as a task that has multiple predecessors or is the
// final task in a chain (receives multiple inputs).
type PhaseCalculator struct{}

// CalculatePhases calculates optimal phase offsets for all tasks
// Returns a map of task_name -> phase_offset_microseconds
//
// Algorithm:
// 1. Build a complete DAG from task dependencies
// 2. Identify all in-degree counts for each task (number of inputs)
// 3. Find the longest path to each sink task (task with multiple inputs)
// 4. Use the longest path chain as the reference for phase calculation
// 5. Calculate phases via reverse traversal from the sink
func (c *PhaseCalculator) CalculatePhases(tasks []*TaskSpec) (map[string]int, error) {
	if len(tasks) == 0 {
		return make(map[string]int), nil
	}

	// 1. Build task lookup and in-degree map
	taskMap := make(map[string]*TaskSpec)
	inDegree := make(map[string]int)

	for _, task := range tasks {
		taskMap[task.Name] = task
		inDegree[task.Name] = 0
	}

	// Count in-degrees (number of predecessors for each task)
	for _, task := range tasks {
		for _, dep := range task.Dependencies {
			if _, exists := taskMap[dep]; exists {
				inDegree[task.Name]++
			}
		}
	}

	// 2. Find sink tasks (tasks with multiple inputs or highest in-degree)
	sinkTasks := c.findSinkTasks(tasks, inDegree)
	if len(sinkTasks) == 0 {
		return make(map[string]int), fmt.Errorf("no sink tasks found in DAG")
	}

	// 3. For each sink task, find the longest path leading to it
	// and use that as the reference chain for phase calculation
	allPhases := make(map[string]float64)

	for _, sinkTaskName := range sinkTasks {
		// Find longest path to this sink
		longestChain := c.findLongestPathToSink(sinkTaskName, taskMap)
		if len(longestChain) == 0 {
			continue
		}

		// Calculate phases using this chain with the sink as reference
		chainPhases, err := c.calculateChainPhasesWithSink(longestChain, sinkTaskName)
		if err != nil {
			return nil, fmt.Errorf("failed to calculate phases for sink %s: %v", sinkTaskName, err)
		}

		// Merge chain phases (don't override if already set from longer chain)
		for taskName, phase := range chainPhases {
			// Keep the phase if already set (from longer chain) or set new one
			if _, exists := allPhases[taskName]; !exists {
				allPhases[taskName] = phase
			}
		}
	}

	// 4. Ensure all tasks have a phase offset (use 0 for tasks not in any chain)
	for _, task := range tasks {
		if _, exists := allPhases[task.Name]; !exists {
			allPhases[task.Name] = 0.0
		}
	}

	// 5. Convert to microseconds and return
	result := make(map[string]int)
	for taskName, phase := range allPhases {
		result[taskName] = int(phase * 1000) // Convert ms to microseconds
	}

	return result, nil
}

// findSinkTasks identifies sink tasks in the DAG.
// A sink task is one that receives input from multiple sources (in-degree > 1)
// or is the final task with highest out-degree.
// If no multi-input task exists, returns the task with highest in-degree.
func (c *PhaseCalculator) findSinkTasks(tasks []*TaskSpec, inDegree map[string]int) []string {
	var multiInputTasks []string
	var maxInDegree int
	var maxInDegreeTask string

	for _, task := range tasks {
		degree := inDegree[task.Name]

		// Check if this is a multi-input task
		if degree > 1 {
			multiInputTasks = append(multiInputTasks, task.Name)
		}

		// Track task with highest in-degree as fallback
		if degree > maxInDegree {
			maxInDegree = degree
			maxInDegreeTask = task.Name
		}
	}

	// Prefer multi-input tasks, fall back to max in-degree task
	if len(multiInputTasks) > 0 {
		return multiInputTasks
	}

	if maxInDegreeTask != "" {
		return []string{maxInDegreeTask}
	}

	return nil
}

// findLongestPathToSink finds the longest path from any root task to the given sink task.
// Uses DFS with memoization to find the path with maximum length.
func (c *PhaseCalculator) findLongestPathToSink(sinkTaskName string, taskMap map[string]*TaskSpec) []*TaskSpec {
	// Build reverse dependency graph (successors)
	successors := make(map[string][]string)
	for _, task := range taskMap {
		for _, dep := range task.Dependencies {
			successors[dep] = append(successors[dep], task.Name)
		}
	}

	// Find longest path using DFS from all tasks back to sink
	var longestPath []*TaskSpec
	var maxLength int

	// Try starting from each task
	for startTaskName := range taskMap {
		path := c.dfsToSink(startTaskName, sinkTaskName, successors, taskMap, make(map[string]bool))
		if len(path) > maxLength {
			maxLength = len(path)
			longestPath = path
		}
	}

	return longestPath
}

// dfsToSink performs DFS from startTask to sinkTask, returning the path if found
func (c *PhaseCalculator) dfsToSink(currentTaskName, sinkTaskName string, successors map[string][]string,
	taskMap map[string]*TaskSpec, visited map[string]bool) []*TaskSpec {

	if visited[currentTaskName] {
		return nil
	}

	visited[currentTaskName] = true
	defer func() { visited[currentTaskName] = false }()

	currentTask := taskMap[currentTaskName]
	path := []*TaskSpec{currentTask}

	// Base case: reached sink
	if currentTaskName == sinkTaskName {
		return path
	}

	// Try all successor paths
	for _, successor := range successors[currentTaskName] {
		subPath := c.dfsToSink(successor, sinkTaskName, successors, taskMap, visited)
		if len(subPath) > 0 {
			return append(path, subPath...)
		}
	}

	return nil
}

// calculateChainPhasesWithSink calculates phase offsets for a chain using the given sink task as reference.
// The sink task (which receives multiple inputs) has phase offset 0, and predecessors are
// calculated via reverse traversal using the optimal phase difference formula.
func (c *PhaseCalculator) calculateChainPhasesWithSink(chain []*TaskSpec, sinkTaskName string) (map[string]float64, error) {

	phases := make(map[string]float64)

	if len(chain) == 0 {
		return phases, nil
	}

	// Find sink task position in chain
	var sinkIndex int = -1
	for i, task := range chain {
		if task.Name == sinkTaskName {
			sinkIndex = i
			break
		}
	}

	if sinkIndex == -1 {
		// Sink not in chain, shouldn't happen
		return phases, fmt.Errorf("sink task %s not found in chain", sinkTaskName)
	}

	// Set sink phase to 0 (base reference point)
	phases[sinkTaskName] = 0.0

	// Work backwards from sink to calculate phases for preceding tasks
	for i := sinkIndex - 1; i >= 0; i-- {
		currentTask := chain[i]
		nextTask := chain[i+1]

		// Calculate phase difference using optimal formula
		phaseDiff := c.OptimalPhaseDifference(currentTask.Period, nextTask.Period, currentTask.WCET)

		// Current task phase = Next task phase + phase difference
		phases[currentTask.Name] = phases[nextTask.Name] + phaseDiff
	}

	// Work forward from sink to calculate phases for succeeding tasks (if any)
	for i := sinkIndex + 1; i < len(chain); i++ {
		currentTask := chain[i]

		// For tasks after sink, maintain their phase relative to sink
		// We use 0 as default for downstream tasks
		if _, exists := phases[currentTask.Name]; !exists {
			phases[currentTask.Name] = 0.0
		}
	}

	return phases, nil
}


// OptimalPhaseDifference implements the core algorithm for phase calculation
// Formula: -WCET_pre + ceil(WCET_pre / GCD) * GCD
func (c *PhaseCalculator) OptimalPhaseDifference(periodPre, periodPost int, wcetPre float64) float64 {
	// Calculate GCD (Greatest Common Divisor)
	g := float64(c.gcd(periodPre, periodPost))

	// Implement: -WCET_pre + ceil(WCET_pre / G) * G
	return -wcetPre + math.Ceil(wcetPre/g)*g
}

// gcd calculates the greatest common divisor
func (c *PhaseCalculator) gcd(a, b int) int {
	for b != 0 {
		a, b = b, a%b
	}
	return a
}

// ValidateDAG performs comprehensive DAG validation.
// Checks that:
// 1. All dependencies reference existing tasks
// 2. No circular dependencies exist (using topological sort)
func (c *PhaseCalculator) ValidateDAG(tasks []*TaskSpec) error {
	if len(tasks) == 0 {
		return nil
	}

	taskMap := make(map[string]*TaskSpec)
	inDegree := make(map[string]int)
	adjList := make(map[string][]string)

	// Build task lookup map and initialize in-degree
	for _, task := range tasks {
		taskMap[task.Name] = task
		inDegree[task.Name] = 0
	}

	// Check that all dependencies exist and build adjacency list
	for _, task := range tasks {
		for _, dep := range task.Dependencies {
			if dep == "" {
				continue
			}
			if _, exists := taskMap[dep]; !exists {
				return fmt.Errorf("task %s has undefined dependency: %s", task.Name, dep)
			}
			// Build adjacency list and count in-degree
			adjList[dep] = append(adjList[dep], task.Name)
			inDegree[task.Name]++
		}
	}

	// Topological sort using Kahn's algorithm to detect cycles
	var queue []string
	for taskName, degree := range inDegree {
		if degree == 0 {
			queue = append(queue, taskName)
		}
	}

	visitedCount := 0
	for len(queue) > 0 {
		current := queue[0]
		queue = queue[1:]
		visitedCount++

		for _, neighbor := range adjList[current] {
			inDegree[neighbor]--
			if inDegree[neighbor] == 0 {
				queue = append(queue, neighbor)
			}
		}
	}

	// If not all tasks were visited, there's a cycle
	if visitedCount != len(tasks) {
		return fmt.Errorf("circular dependency detected in task DAG")
	}

	return nil
}
