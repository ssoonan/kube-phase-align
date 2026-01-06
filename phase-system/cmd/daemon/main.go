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
	"context"
	"flag"
	"fmt"
	"log"
	"net"
	"os"
	"os/signal"
	"strconv"
	"strings"
	"sync"
	"syscall"
	"time"

	"golang.org/x/sys/unix"
	metav1 "k8s.io/apimachinery/pkg/apis/meta/v1"
	"k8s.io/apimachinery/pkg/watch"
	"k8s.io/client-go/kubernetes"
	"k8s.io/client-go/rest"

	"github.com/SNU-RTOS/RTACC/pkg/protocol"
)

// PhaseDaemon implements the phase offset daemon for Kubernetes.
// It watches the ConfigMap containing phase offsets and serves UDS requests
// from tasks to calculate their activation times (T0).
// In mock mode, it can run standalone without Kubernetes.
type PhaseDaemon struct {
	clientset *kubernetes.Clientset
	namespace string

	// In-memory cache of phase offsets
	offsetsMutex  sync.RWMutex
	offsets       map[string]int // task_name -> phase_offset_microseconds
	periods       map[string]int // task_name -> period_milliseconds
	hyperperiods  map[string]int // task_name -> task's chain's hyperperiod_milliseconds
	initLatencies map[string]int // task_name -> init_latency_microseconds

	// UDS server configuration
	socketPath string

	// Mock mode flag (for standalone testing without K8s)
	mockMode bool

	// Stop signal for graceful shutdown
	done chan struct{}
}

// NewPhaseDaemon creates a new phase daemon instance
func NewPhaseDaemon(namespace, socketPath string, mockMode bool) (*PhaseDaemon, error) {
	var clientset *kubernetes.Clientset

	// Load Kubernetes client only if not in mock mode
	if !mockMode {
		config, err := rest.InClusterConfig()
		if err != nil {
			return nil, fmt.Errorf("failed to load in-cluster config: %v", err)
		}

		var configErr error
		clientset, configErr = kubernetes.NewForConfig(config)
		if configErr != nil {
			return nil, fmt.Errorf("failed to create clientset: %v", configErr)
		}
	}

	return &PhaseDaemon{
		clientset:     clientset,
		namespace:     namespace,
		offsets:       make(map[string]int),
		periods:       make(map[string]int),
		hyperperiods:  make(map[string]int),
		initLatencies: make(map[string]int),
		socketPath:    socketPath,
		mockMode:      mockMode,
		done:          make(chan struct{}),
	}, nil
}

// Start starts the daemon: ConfigMap watcher and UDS server
func (d *PhaseDaemon) Start(ctx context.Context) error {
	log.Printf("Phase Daemon starting (namespace=%s, socket=%s, mockMode=%v)\n",
		d.namespace, d.socketPath, d.mockMode)

	// In normal mode, load ConfigMap; in mock mode, offsets should be pre-loaded
	if !d.mockMode {
		err := d.loadConfigMap(ctx)
		if err != nil {
			log.Printf("Warning: failed to load initial ConfigMap: %v", err)
		}

		// Start ConfigMap watcher in a goroutine
		go d.watchConfigMap(ctx)
	} else {
		log.Println("Running in mock mode - ConfigMap watch disabled")
	}

	// Start UDS server in a goroutine
	go d.startUDSServer(ctx)

	// Wait for completion signal
	<-d.done
	return nil
}

// Stop gracefully stops the daemon
func (d *PhaseDaemon) Stop() {
	close(d.done)
}

// LoadMockConfig loads phase offsets from string for testing
// Expected format: task1:phase:period:hyperperiod:init-latency,task2:phase:period:hyperperiod:init-latency,...
// Example: "detection:42000:200:6600:800,lidar:35000:33:6600:800"
func (d *PhaseDaemon) LoadMockConfig(configStr string) error {
	d.offsetsMutex.Lock()
	defer d.offsetsMutex.Unlock()

	// Parse comma-separated task configs
	tasks := strings.Split(configStr, ",")
	for _, taskConfig := range tasks {
		parts := strings.Split(strings.TrimSpace(taskConfig), ":")
		if len(parts) < 4 {
			log.Printf("Warning: invalid task config format (expected at least 4 parts): %s\n", taskConfig)
			continue
		}

		taskName := parts[0]
		phaseStr := parts[1]
		periodStr := parts[2]
		hyperperiodStr := parts[3]

		// Parse phase (offset)
		phase, err := strconv.Atoi(phaseStr)
		if err != nil {
			log.Printf("Warning: invalid phase for task %s: %v\n", taskName, err)
			continue
		}

		// Parse period
		period, err := strconv.Atoi(periodStr)
		if err != nil {
			log.Printf("Warning: invalid period for task %s: %v\n", taskName, err)
			continue
		}

		// Parse hyperperiod
		hyperperiod, err := strconv.Atoi(hyperperiodStr)
		if err != nil {
			log.Printf("Warning: invalid hyperperiod for task %s: %v\n", taskName, err)
			continue
		}

		d.offsets[taskName] = phase
		d.periods[taskName] = period
		d.hyperperiods[taskName] = hyperperiod

		// Parse init-latency (optional, defaults to 0)
		if len(parts) >= 5 {
			initLatencyStr := parts[4]
			initLatency, err := strconv.Atoi(initLatencyStr)
			if err != nil {
				log.Printf("Warning: invalid init-latency for task %s: %v, using 0\n", taskName, err)
				initLatency = 0
			}
			d.initLatencies[taskName] = initLatency
		} else {
			d.initLatencies[taskName] = 0
		}
	}

	log.Printf("Loaded mock config: %d tasks\n", len(d.offsets))
	log.Printf("  Phase offsets: %v\n", d.offsets)
	log.Printf("  Periods: %v\n", d.periods)
	log.Printf("  Hyperperiods: %v\n", d.hyperperiods)
	log.Printf("  Init latencies: %v\n", d.initLatencies)

	for taskName := range d.offsets {
		offset := d.offsets[taskName]
		period := d.periods[taskName]
		hyperperiod := d.hyperperiods[taskName]
		initLatency := d.initLatencies[taskName]
		log.Printf("  %s: phase=%d us, period=%d ms, hyperperiod=%d ms, init-latency=%d us\n",
			taskName, offset, period, hyperperiod, initLatency)
	}

	return nil
}

// loadConfigMap loads phase offsets from the ConfigMap
func (d *PhaseDaemon) loadConfigMap(ctx context.Context) error {
	configMap, err := d.clientset.CoreV1().ConfigMaps(d.namespace).Get(ctx, "phase-offsets", metav1.GetOptions{})
	if err != nil {
		return fmt.Errorf("failed to get ConfigMap: %v", err)
	}

	d.offsetsMutex.Lock()
	defer d.offsetsMutex.Unlock()

	// Clear and reload
	d.offsets = make(map[string]int)
	d.periods = make(map[string]int)
	d.hyperperiods = make(map[string]int)
	d.initLatencies = make(map[string]int)

	for key, value := range configMap.Data {
		// Parse key to determine type and extract task name
		var taskName string
		var entryType string

		if strings.HasSuffix(key, ".period") {
			entryType = "period"
			taskName = strings.TrimSuffix(key, ".period")
		} else if strings.HasSuffix(key, ".hyperperiod") {
			entryType = "hyperperiod"
			taskName = strings.TrimSuffix(key, ".hyperperiod")
		} else if strings.HasSuffix(key, ".phase") {
			entryType = "phase"
			taskName = strings.TrimSuffix(key, ".phase")
		} else if strings.HasSuffix(key, ".init-latency") {
			entryType = "init-latency"
			taskName = strings.TrimSuffix(key, ".init-latency")
		} else {
			// Skip unknown entries (for forward compatibility)
			continue
		}

		// Parse value as integer
		intValue, err := strconv.Atoi(value)
		if err != nil {
			log.Printf("Warning: invalid value for %s.%s: %s (error: %v)\n",
				taskName, entryType, value, err)
			continue
		}

		// Store in appropriate map based on entry type
		switch entryType {
		case "phase":
			d.offsets[taskName] = intValue
		case "period":
			d.periods[taskName] = intValue
		case "hyperperiod":
			d.hyperperiods[taskName] = intValue
		case "init-latency":
			d.initLatencies[taskName] = intValue
		}
	}

	log.Printf("Loaded %d phase offsets, %d task periods, %d hyperperiods, and %d init-latencies from ConfigMap\n",
		len(d.offsets), len(d.periods), len(d.hyperperiods), len(d.initLatencies))

	return nil
}

// watchConfigMap watches for ConfigMap changes and updates the cache
func (d *PhaseDaemon) watchConfigMap(ctx context.Context) {
	log.Println("ConfigMap watcher started")

	for {
		// 이러면 configmap 하나만 계속 관찰하는데,, 얘가 늦게 시작할 수도 있으니 초기 데이터를 받는 것도 필요하려나?
		watcher, err := d.clientset.CoreV1().ConfigMaps(d.namespace).Watch(ctx, metav1.ListOptions{
			FieldSelector: "metadata.name=phase-offsets",
		})
		if err != nil {
			log.Printf("Error creating watcher: %v, retrying in 5s\n", err)
			time.Sleep(5 * time.Second)
			continue
		}
		for event := range watcher.ResultChan() {
			switch event.Type {
			case watch.Modified:
				log.Println("ConfigMap modified, reloading...")
				if err := d.loadConfigMap(ctx); err != nil {
					log.Printf("Error reloading ConfigMap: %v\n", err)
				}
			case watch.Deleted:
				log.Println("ConfigMap deleted, clearing cache")
				d.offsetsMutex.Lock()
				d.offsets = make(map[string]int)
				d.periods = make(map[string]int)
				d.hyperperiods = make(map[string]int)
				d.initLatencies = make(map[string]int)
				d.offsetsMutex.Unlock()
			case watch.Error:
				log.Printf("Watch error: %v\n", event.Object)
				goto retry
			}
		}

	retry:
		watcher.Stop()
		time.Sleep(1 * time.Second)
	}
}

// startUDSServer starts the Unix Domain Socket server
func (d *PhaseDaemon) startUDSServer(ctx context.Context) {
	log.Printf("UDS server starting on %s\n", d.socketPath)

	// Remove existing socket file
	_ = os.Remove(d.socketPath)

	// Create socket directory if needed
	socketDir := d.socketPath[:strings.LastIndex(d.socketPath, "/")]
	if err := os.MkdirAll(socketDir, 0755); err != nil {
		log.Fatalf("Failed to create socket directory: %v", err)
	}

	// Listen on UDS socket
	listener, err := net.Listen("unix", d.socketPath)
	if err != nil {
		log.Fatalf("Failed to listen on UDS socket: %v", err)
	}
	defer listener.Close()

	// Set socket permissions
	if err := os.Chmod(d.socketPath, 0666); err != nil {
		log.Fatalf("Failed to chmod socket: %v", err)
	}

	log.Println("UDS server listening")

	// Accept connections
	for {
		select {
		case <-ctx.Done():
			return
		default:
		}

		conn, err := listener.Accept()
		if err != nil {
			log.Printf("Error accepting connection: %v\n", err)
			continue
		}

		// Handle connection in goroutine
		go d.handleClient(conn)
	}
}

// handleClient processes a client request
func (d *PhaseDaemon) handleClient(conn net.Conn) {
	defer conn.Close()

	// Read request (32 bytes: task name)
	request := make([]byte, protocol.RequestSize)
	n, err := conn.Read(request)
	if err != nil {
		log.Printf("Error reading request: %v\n", err)
		return
	}

	if n != protocol.RequestSize {
		log.Printf("Invalid request size: %d (expected %d)\n", n, protocol.RequestSize)
		return
	}

	// Parse request
	taskName := strings.TrimRight(string(request), "\x00")
	log.Printf("Received request for task: %s\n", taskName)

	// Get phase offset, period, hyperperiod, and init-latency
	d.offsetsMutex.RLock()
	phaseOffsetUs, hasOffset := d.offsets[taskName]
	periodMs, hasPeriod := d.periods[taskName]
	hyperperiodMs, hasHyperperiod := d.hyperperiods[taskName]
	initLatencyUs, hasInitLatency := d.initLatencies[taskName]
	d.offsetsMutex.RUnlock()

	if !hasOffset || !hasPeriod || !hasHyperperiod {
		log.Printf("Task %s not found in phase offsets\n", taskName)
		response := protocol.NewPhaseDaemonErrorResponse()
		d.sendResponse(conn, response)
		return
	}

	// Default init-latency to 0 if not specified
	if !hasInitLatency {
		initLatencyUs = 0
	}

	// Calculate activation time (T0) accounting for init-latency
	tvSec, tvNsec := d.calculateActivationTime(phaseOffsetUs, periodMs, hyperperiodMs, initLatencyUs)

	// Convert phase offset to nanoseconds
	phaseOffsetNs := uint64(phaseOffsetUs) * 1000

	// Send response with phase offset
	response := protocol.NewPhaseDaemonResponse(tvSec, tvNsec, phaseOffsetNs)
	d.sendResponse(conn, response)

	log.Printf("Task %s: T0 = %d.%09d (sec.nsec), Phase offset = %d us, Init latency = %d us\n",
		taskName, tvSec, tvNsec, phaseOffsetUs, initLatencyUs)
}

// calculateActivationTime calculates the T0 (first activation time) for a task.
// Algorithm:
// 1. base_time_us = (⌊now_us / hyperperiod_us⌋ + 1) × hyperperiod_us
// 2. candidate_time_us = base_time_us + phase_offset_us
// 3. k = ⌈(candidate_time_us - now_us) / period_us⌉
// 4. next_activation_us = candidate_time_us - k × period_us
// 5. adjusted_activation_us = next_activation_us - init_latency_us
// 6. If adjusted time is in the past, add one period
// 7. Convert to sec/nsec
func (d *PhaseDaemon) calculateActivationTime(phaseOffsetUs int, periodMs int, hyperperiodMs int, initLatencyUs int) (uint64, uint64) {
	// Current time in microseconds using CLOCK_MONOTONIC (same clock as C++ side)
	var ts unix.Timespec
	if err := unix.ClockGettime(unix.CLOCK_MONOTONIC, &ts); err != nil {
		log.Printf("Warning: failed to get CLOCK_MONOTONIC time: %v", err)
		return 0, 0
	}

	nowUs := int64(ts.Sec)*1000000 + int64(ts.Nsec)/1000

	// Convert period and hyperperiod to microseconds
	periodUs := int64(periodMs) * 1000
	hyperPeriodUs := int64(hyperperiodMs) * 1000

	// 1. Calculate next hyperperiod boundary
	hyperperiodBase := ((nowUs / hyperPeriodUs) + 1) * hyperPeriodUs

	// 2. Calculate candidate time with phase offset
	candidateTimeUs := hyperperiodBase + int64(phaseOffsetUs)

	// 3. Calculate offset k
	// If candidate is in the past, find the next valid activation
	timeDiff := candidateTimeUs - nowUs
	var nextActivationUs int64
	if timeDiff <= 0 {
		// Calculate how many periods to add to get future time
		k := (nowUs - candidateTimeUs + periodUs) / periodUs
		nextActivationUs = candidateTimeUs + k*periodUs
	} else {
		// 4. Find the first activation within this hyperperiod
		k := timeDiff / periodUs // Floor division (정수 나눗셈)
		nextActivationUs = candidateTimeUs - k*periodUs

		// Make sure it's in the future (should always be true with floor division)
		if nextActivationUs <= nowUs {
			nextActivationUs += periodUs
		}
	}

	// 5. Subtract init-latency
	adjustedActivationUs := nextActivationUs - int64(initLatencyUs)

	// 6. Check if adjusted time is in the past
	if adjustedActivationUs <= nowUs {
		// If too late, add one period to get next valid activation
		adjustedActivationUs += periodUs
		log.Printf("Init-latency adjustment caused past time, adding one period (%d ms)\n", periodMs)
	}

	// 7. Convert to sec/nsec
	tvSec := uint64(adjustedActivationUs / 1000000)
	tvNsec := uint64((adjustedActivationUs % 1000000) * 1000)

	return tvSec, tvNsec
}

// sendResponse sends a response over the connection
func (d *PhaseDaemon) sendResponse(conn net.Conn, response *protocol.PhaseDaemonResponse) {
	// Serialize response to binary format
	// Response structure: tvSec (8) + tvNsec (8) + status (4) + reserved (4) + phase (8) = 32 bytes
	buf := make([]byte, protocol.ResponseSize)

	// Pack binary (little-endian)
	copy(buf[0:8], toBytes(response.TvSec))
	copy(buf[8:16], toBytes(response.TvNsec))
	copy(buf[16:20], toBytes(uint32(response.Status)))
	copy(buf[20:24], toBytes(response.Reserved))
	copy(buf[24:32], toBytes(response.Phase))

	if _, err := conn.Write(buf); err != nil {
		log.Printf("Error writing response: %v\n", err)
	}
}

// toBytes converts uint64/uint32 to little-endian bytes
func toBytes(v interface{}) []byte {
	switch val := v.(type) {
	case uint64:
		return []byte{
			byte(val), byte(val >> 8), byte(val >> 16), byte(val >> 24),
			byte(val >> 32), byte(val >> 40), byte(val >> 48), byte(val >> 56),
		}
	case uint32:
		return []byte{
			byte(val), byte(val >> 8), byte(val >> 16), byte(val >> 24),
		}
	}
	return nil
}

func main() {
	// Parse flags
	namespace := flag.String("namespace", "default", "Kubernetes namespace")
	socketPath := flag.String("socket", protocol.PhaseDaemonSocket, "UDS socket path")
	mockMode := flag.Bool("mock", false, "Run in mock mode (standalone, no K8s)")
	mockConfig := flag.String("mock-config", "",
		"Mock config (comma-separated): task1:phase:period:hyperperiod,task2:phase:period:hyperperiod\n"+
			"Example: detection:42000:200:6600,lidar:35000:33:13200,localization:28000:33:13200")

	flag.Parse()

	// Create daemon
	daemon, err := NewPhaseDaemon(*namespace, *socketPath, *mockMode)
	if err != nil {
		log.Fatalf("Failed to create daemon: %v", err)
	}

	// Load mock config if provided
	if *mockMode && *mockConfig != "" {
		if err := daemon.LoadMockConfig(*mockConfig); err != nil {
			log.Fatalf("Failed to load mock config: %v", err)
		}
	}

	// Set up signal handling for graceful shutdown
	sigChan := make(chan os.Signal, 1)
	signal.Notify(sigChan, syscall.SIGINT, syscall.SIGTERM)

	go func() {
		sig := <-sigChan
		log.Printf("Received signal: %v, shutting down...\n", sig)
		daemon.Stop()
	}()

	// Start daemon
	ctx := context.Background()
	if err := daemon.Start(ctx); err != nil {
		log.Fatalf("Daemon error: %v", err)
	}
}
