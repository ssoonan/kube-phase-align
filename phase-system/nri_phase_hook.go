package main

import (
	"context"
	"fmt"
	"log"
	"os"

	"github.com/containerd/nri/pkg/api"
	"github.com/containerd/nri/pkg/stub"
)

const (
	// Plugin name
	PluginName = "phase-hook"

	// Hook binary path on host
	HookBinaryPath = "/opt/nri/hooks/phase-alignment-hook"

	// Target namespace for real-time tasks
	TargetNamespace = "rtacc"
)

// PhaseHookPlugin implements NRI plugin for injecting phase alignment hooks
type PhaseHookPlugin struct{}

// Configure is called when the plugin is loaded
func (p *PhaseHookPlugin) Configure(ctx context.Context, config, runtime, version string) (stub.EventMask, error) {
	log.Printf("[PhaseHookPlugin] Configured: runtime=%s, version=%s\n", runtime, version)
	// Return 0 to let the stub discover handlers automatically
	return 0, nil
}

// Synchronize is called to synchronize the plugin state
func (p *PhaseHookPlugin) Synchronize(ctx context.Context, pods []*api.PodSandbox, containers []*api.Container) ([]*api.ContainerUpdate, error) {
	log.Printf("[PhaseHookPlugin] Synchronizing %d pods and %d containers\n", len(pods), len(containers))
	return nil, nil
}

// RunPodSandbox is called when a pod sandbox is created
func (p *PhaseHookPlugin) RunPodSandbox(ctx context.Context, pod *api.PodSandbox) error {
	log.Printf("[PhaseHookPlugin] Running pod sandbox: %s (namespace: %s)\n", pod.Id, pod.Namespace)
	return nil
}

// StopPodSandbox is called when a pod sandbox is stopped
func (p *PhaseHookPlugin) StopPodSandbox(ctx context.Context, pod *api.PodSandbox) error {
	log.Printf("[PhaseHookPlugin] Stopping pod sandbox: %s\n", pod.Id)
	return nil
}

// RemovePodSandbox is called when a pod sandbox is removed
func (p *PhaseHookPlugin) RemovePodSandbox(ctx context.Context, pod *api.PodSandbox) error {
	log.Printf("[PhaseHookPlugin] Removing pod sandbox: %s\n", pod.Id)
	return nil
}

// CreateContainer is called when a container is created
// This is where we inject the OCI startContainer hook
func (p *PhaseHookPlugin) CreateContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) (*api.ContainerAdjustment, []*api.ContainerUpdate, error) {
	log.Printf("[PhaseHookPlugin] Creating container: %s in pod %s (namespace: %s)\n",
		container.Id, pod.Id, pod.Namespace)

	// Check if this pod is in the rtacc namespace (real-time tasks)
	if pod.Namespace != TargetNamespace {
		log.Printf("[PhaseHookPlugin] Skipping hook injection - namespace %s != %s\n",
			pod.Namespace, TargetNamespace)
		return nil, nil, nil
	}

	// Check if this is a task (not system daemon)
	// Only inject hooks for pods with type=task label
	podType := pod.Labels["type"]
	if podType != "task" {
		log.Printf("[PhaseHookPlugin] Skipping non-task pod (type=%s)\n", podType)
		return nil, nil, nil
	}

	// Extract task name from 'app' label
	// Use pod.Labels["app"] to get the actual task name (e.g., "detection", "lidar-grabber")
	taskName := pod.Labels["app"]
	if taskName == "" {
		log.Printf("[PhaseHookPlugin] WARNING: Pod has no 'app' label, skipping hook injection\n")
		return nil, nil, nil
	}

	log.Printf("[PhaseHookPlugin] Injecting phase alignment hook for task: %s\n", taskName)

	// Create ContainerAdjustment to inject OCI hooks
	adjust := &api.ContainerAdjustment{
		Hooks: &api.Hooks{
			// StartContainer hook runs after container creation but before execve
			StartContainer: []*api.Hook{
				{
					Path: HookBinaryPath,
					Args: []string{"phase-alignment-hook"}, // argv[0]
					Env: []string{
						fmt.Sprintf("TASK_NAME=%s", taskName),
						// Optional: pass epsilon_t if available
						// fmt.Sprintf("TASK_INIT_LATENCY_US=%s", getInitLatency(taskName)),
					},
					// Timeout: 30 seconds (allow up to 30s for phase alignment)
					Timeout: &api.OptionalInt{Value: 30},
				},
			},
		},
	}

	log.Printf("[PhaseHookPlugin] Successfully injected hook for task %s\n", taskName)
	return adjust, nil, nil
}

// PostCreateContainer is called after a container is created
func (p *PhaseHookPlugin) PostCreateContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) error {
	log.Printf("[PhaseHookPlugin] Post-creating container: %s\n", container.Id)
	return nil
}

// StartContainer is called when a container is started
func (p *PhaseHookPlugin) StartContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) error {
	log.Printf("[PhaseHookPlugin] Starting container: %s\n", container.Id)
	return nil
}

// PostStartContainer is called after a container is started
func (p *PhaseHookPlugin) PostStartContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) error {
	log.Printf("[PhaseHookPlugin] Post-starting container: %s\n", container.Id)
	return nil
}

// UpdateContainer is called when a container is updated
func (p *PhaseHookPlugin) UpdateContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container, resources *api.LinuxResources) ([]*api.ContainerUpdate, error) {
	log.Printf("[PhaseHookPlugin] Updating container: %s\n", container.Id)
	return nil, nil
}

// PostUpdateContainer is called after a container is updated
func (p *PhaseHookPlugin) PostUpdateContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) error {
	log.Printf("[PhaseHookPlugin] Post-updating container: %s\n", container.Id)
	return nil
}

// StopContainer is called when a container is stopped
func (p *PhaseHookPlugin) StopContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) error {
	log.Printf("[PhaseHookPlugin] Stopping container: %s\n", container.Id)
	return nil
}

// RemoveContainer is called when a container is removed
func (p *PhaseHookPlugin) RemoveContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) error {
	log.Printf("[PhaseHookPlugin] Removing container: %s\n", container.Id)
	return nil
}

func main() {
	// Create plugin instance
	plugin := &PhaseHookPlugin{}

	// Create NRI stub
	nriStub, err := stub.New(plugin)
	if err != nil {
		log.Fatalf("[PhaseHookPlugin] Failed to create NRI plugin stub: %v", err)
	}
	log.Printf("[PhaseHookPlugin] Starting NRI plugin: %s\n", PluginName)

	// Run plugin (blocks until shutdown)
	if err := nriStub.Run(context.Background()); err != nil {
		log.Printf("[PhaseHookPlugin] Plugin exited with error: %v\n", err)
		os.Exit(1)
	}

	log.Printf("[PhaseHookPlugin] Plugin exited gracefully\n")
}
