package main

import (
	"context"
	"log"
	"os"

	"github.com/containerd/nri/pkg/api"
	"github.com/containerd/nri/pkg/stub"
)

const (
	// Plugin name
	PluginName = "phase-hook"

	// Wrapper binary path (host path, mounted into containers)
	WrapperBinaryPath = "/opt/nri/hooks/phase-wrapper"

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
// This is where we modify process.args to inject phase wrapper
func (p *PhaseHookPlugin) CreateContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) (*api.ContainerAdjustment, []*api.ContainerUpdate, error) {
	log.Printf("[PhaseHookPlugin] Creating container: %s in pod %s (namespace: %s)\n",
		container.Id, pod.Id, pod.Namespace)

	// Check if this pod is in the rtacc namespace (real-time tasks)
	if pod.Namespace != TargetNamespace {
		log.Printf("[PhaseHookPlugin] Skipping args injection - namespace %s != %s\n",
			pod.Namespace, TargetNamespace)
		return nil, nil, nil
	}

	// Check if this is a task (not system daemon)
	// Only inject wrapper for pods with type=task label
	podType := pod.Labels["type"]
	if podType != "task" {
		log.Printf("[PhaseHookPlugin] Skipping non-task pod (type=%s)\n", podType)
		return nil, nil, nil
	}

	// Extract task name from 'app' label
	taskName := pod.Labels["app"]
	if taskName == "" {
		log.Printf("[PhaseHookPlugin] WARNING: Pod has no 'app' label, skipping args injection\n")
		return nil, nil, nil
	}

	// Get original args from container
	originalArgs := container.Args
	if len(originalArgs) == 0 {
		log.Printf("[PhaseHookPlugin] WARNING: Container has no args, skipping injection\n")
		return nil, nil, nil
	}

	log.Printf("[PhaseHookPlugin] Original args for task %s: %v\n", taskName, originalArgs)

	// Create new args with wrapper prepended
	// New format: [phase-wrapper, task_name, original_arg0, original_arg1, ...]
	newArgs := make([]string, 0, len(originalArgs)+2)
	newArgs = append(newArgs, WrapperBinaryPath)
	newArgs = append(newArgs, taskName)
	newArgs = append(newArgs, originalArgs...)

	log.Printf("[PhaseHookPlugin] Modified args for task %s: %v\n", taskName, newArgs)

	// Create ContainerAdjustment to modify process.args
	adjust := &api.ContainerAdjustment{
		Args: newArgs,
		Env: []*api.KeyValue{
			{
				Key:   "TASK_NAME",
				Value: taskName,
			},
			{
				Key:   "PHASE_DAEMON_SOCKET",
				Value: "/dev/shm/phase-daemon.sock",
			},
		},
	}

	log.Printf("[PhaseHookPlugin] Successfully injected wrapper for task %s\n", taskName)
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
