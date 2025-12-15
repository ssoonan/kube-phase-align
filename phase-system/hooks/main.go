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
	if pod.GetNamespace() != TargetNamespace {
		return nil, nil, nil
	}

	if pod.GetLabels()["type"] != "task" {
		return nil, nil, nil
	}

	taskName := pod.GetLabels()["app"]
	if taskName == "" {
		return nil, nil, nil
	}

	// GetArgs() 메서드 사용
	originalArgs := container.GetArgs()
	if len(originalArgs) == 0 {
		return nil, nil, nil
	}

	newArgs := []string{WrapperBinaryPath, taskName}
	newArgs = append(newArgs, originalArgs...)

	adjust := &api.ContainerAdjustment{}
	adjust.SetArgs(newArgs)

	log.Printf("[PhaseHookPlugin] Injected wrapper for task %s: %v\n", taskName, newArgs)
	return adjust, nil, nil
}

// PostCreateContainer is called after a container is created
func (p *PhaseHookPlugin) PostCreateContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) error {
	log.Printf("[PhaseHookPlugin] Post-creating container: %s\n", container.Id)

	// CRITICAL: Verify if our adjustment was actually applied
	if pod.Namespace == TargetNamespace && pod.Labels["type"] == "task" {
		log.Printf("[PhaseHookPlugin] ===== POST-CREATE VERIFICATION =====\n")
		log.Printf("[PhaseHookPlugin] Container ID: %s\n", container.Id)
		log.Printf("[PhaseHookPlugin] Task Name (label): %s\n", pod.Labels["app"])
		log.Printf("[PhaseHookPlugin] Final Args: %v\n", container.Args)
		log.Printf("[PhaseHookPlugin] Final Env: %v\n", container.Env)

		// Check if wrapper is in args
		if len(container.Args) > 0 && container.Args[0] == WrapperBinaryPath {
			log.Printf("[PhaseHookPlugin] ✓ Wrapper injection CONFIRMED\n")
		} else {
			log.Printf("[PhaseHookPlugin] ✗ WARNING: Wrapper NOT in args! Args[0] = %s\n",
				container.Args[0])
		}
		log.Printf("[PhaseHookPlugin] ===================================\n")
	}

	return nil
}

// StartContainer is called when a container is started
func (p *PhaseHookPlugin) StartContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) error {
	log.Printf("[PhaseHookPlugin] Starting container: %s\n", container.Id)

	// Final verification at start time
	if pod.Namespace == TargetNamespace && pod.Labels["type"] == "task" {
		log.Printf("[PhaseHookPlugin] ===== START-TIME VERIFICATION =====\n")
		log.Printf("[PhaseHookPlugin] Task: %s\n", pod.Labels["app"])
		log.Printf("[PhaseHookPlugin] Args at start: %v\n", container.Args)
		log.Printf("[PhaseHookPlugin] Env at start: %v\n", container.Env)
		if len(container.Args) > 0 && container.Args[0] == WrapperBinaryPath {
			log.Printf("[PhaseHookPlugin] ✓ Container will execute with wrapper\n")
		} else {
			log.Printf("[PhaseHookPlugin] ✗ CRITICAL: Container will execute WITHOUT wrapper!\n")
			log.Printf("[PhaseHookPlugin] This means NRI adjustment was NOT applied by runtime\n")
		}
		log.Printf("[PhaseHookPlugin] ==================================\n")
	}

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
	// socketPath := "/run/k3s/containerd/containerd.sock" // 사용자가 원하는 경로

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
