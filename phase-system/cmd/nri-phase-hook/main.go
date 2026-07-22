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

	// Deployment modes. OCI is retained only for the container-level
	// comparison experiment; LD_PRELOAD is the proposed production path.
	DeploymentModeEnvVar = "PHASE_HOOK_MODE"
	ModeOCIHook          = "oci-hook"
	ModeLDPreload        = "ld-preload"

	// Default paths
	DefaultOCIHookPath   = "/opt/nri/hooks/phase-alignment-hook"
	DefaultLDPreloadPath = "/opt/nri/hooks/libphase_hook.so"
	DefaultNamespace     = "rtacc"
)

// getDeploymentMode returns the deployment mode from environment or default (ld-preload)
func getDeploymentMode() string {
	if mode := os.Getenv(DeploymentModeEnvVar); mode != "" {
		return mode
	}
	return ModeLDPreload // Default to LD_PRELOAD for backward compatibility
}

// getOCIHookPath returns the OCI hook binary path from environment or default
func getOCIHookPath() string {
	if path := os.Getenv("OCI_HOOK_PATH"); path != "" {
		return path
	}
	return DefaultOCIHookPath
}

// getLDPreloadPath returns the LD_PRELOAD library path from environment or default
func getLDPreloadPath() string {
	if path := os.Getenv("LD_PRELOAD_PATH"); path != "" {
		return path
	}
	return DefaultLDPreloadPath
}

// getTargetNamespace returns the target namespace from environment or default
func getTargetNamespace() string {
	if ns := os.Getenv("TARGET_NAMESPACE"); ns != "" {
		return ns
	}
	return DefaultNamespace
}

// PhaseHookPlugin implements NRI plugin for injecting phase alignment hooks
type PhaseHookPlugin struct {
	mode            string
	ociHookPath     string
	ldPreloadPath   string
	targetNamespace string
}

// NewPhaseHookPlugin creates a new plugin instance with configuration from environment
func NewPhaseHookPlugin() *PhaseHookPlugin {
	mode := getDeploymentMode()
	p := &PhaseHookPlugin{
		mode:            mode,
		ociHookPath:     getOCIHookPath(),
		ldPreloadPath:   getLDPreloadPath(),
		targetNamespace: getTargetNamespace(),
	}

	log.Printf("[PhaseHookPlugin] Initialized with mode: %s\n", mode)
	log.Printf("[PhaseHookPlugin]   Target namespace: %s\n", p.targetNamespace)
	if mode == ModeOCIHook {
		log.Printf("[PhaseHookPlugin]   OCI hook path: %s\n", p.ociHookPath)
	} else {
		log.Printf("[PhaseHookPlugin]   LD_PRELOAD path: %s\n", p.ldPreloadPath)
	}

	return p
}

// Configure is called when the plugin is loaded
func (p *PhaseHookPlugin) Configure(ctx context.Context, config, runtime, version string) (stub.EventMask, error) {
	log.Printf("[PhaseHookPlugin] Configured: runtime=%s, version=%s\n", runtime, version)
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

// CreateContainer injects the proposed LD_PRELOAD interposer, or the legacy
// OCI startContainer hook when explicitly selected for a comparison run.
func (p *PhaseHookPlugin) CreateContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) (*api.ContainerAdjustment, []*api.ContainerUpdate, error) {
	// Check if this pod is in target namespace
	if pod.GetNamespace() != p.targetNamespace {
		return nil, nil, nil
	}

	// Check if this is a task pod
	if pod.GetLabels()["type"] != "task" {
		return nil, nil, nil
	}

	// Get task name from label
	taskName := pod.GetLabels()["app"]
	if taskName == "" {
		log.Printf("[PhaseHookPlugin] WARNING: Pod has no 'app' label, skipping hook injection\n")
		return nil, nil, nil
	}

	log.Printf("[PhaseHookPlugin] Injecting phase alignment hook for task: %s (mode: %s)\n",
		taskName, p.mode)

	var adjust *api.ContainerAdjustment

	switch p.mode {
	case ModeOCIHook:
		adjust = p.injectOCIHook(taskName)
	case ModeLDPreload:
		adjust = p.injectLDPreload(taskName)
	default:
		log.Printf("[PhaseHookPlugin] WARNING: Unknown mode %s, using ld-preload\n", p.mode)
		adjust = p.injectLDPreload(taskName)
	}

	return adjust, nil, nil
}

// injectOCIHook injects the legacy container-level comparison hook.
func (p *PhaseHookPlugin) injectOCIHook(taskName string) *api.ContainerAdjustment {
	log.Printf("[PhaseHookPlugin] Injecting LEGACY OCI startContainer comparison hook\n")
	log.Printf("[PhaseHookPlugin]   Hook binary: %s\n", p.ociHookPath)
	log.Printf("[PhaseHookPlugin]   TASK_NAME=%s\n", taskName)

	adjust := &api.ContainerAdjustment{}

	// Add TASK_NAME environment variable
	adjust.AddEnv("TASK_NAME", taskName)

	// Mount hook binary into container (read-only bind mount)
	adjust.AddMount(&api.Mount{
		Source:      p.ociHookPath,
		Destination: p.ociHookPath,
		Type:        "bind",
		Options:     []string{"ro", "bind"},
	})

	log.Printf("[PhaseHookPlugin]   Auto-mounted: %s (ro)\n", p.ociHookPath)

	// Add OCI startContainer hook
	adjust.Hooks = &api.Hooks{
		StartContainer: []*api.Hook{
			{
				Path: p.ociHookPath,
				Args: []string{"phase-alignment-hook"}, // argv[0]
				Env: []string{
					fmt.Sprintf("TASK_NAME=%s", taskName),
				},
				Timeout: &api.OptionalInt{Value: 30}, // 30 seconds timeout
			},
		},
	}

	return adjust
}

// injectLDPreload injects LD_PRELOAD environment variable
func (p *PhaseHookPlugin) injectLDPreload(taskName string) *api.ContainerAdjustment {
	log.Printf("[PhaseHookPlugin] Injecting LD_PRELOAD environment\n")
	log.Printf("[PhaseHookPlugin]   LD_PRELOAD=%s\n", p.ldPreloadPath)
	log.Printf("[PhaseHookPlugin]   TASK_NAME=%s\n", taskName)

	adjust := &api.ContainerAdjustment{}

	// Add environment variables
	adjust.AddEnv("LD_PRELOAD", p.ldPreloadPath)
	adjust.AddEnv("TASK_NAME", taskName)

	// Auto-mount hook library (read-only bind mount)
	adjust.AddMount(&api.Mount{
		Source:      p.ldPreloadPath,
		Destination: p.ldPreloadPath,
		Type:        "bind",
		Options:     []string{"ro", "bind"},
	})

	log.Printf("[PhaseHookPlugin]   Auto-mounted: %s (ro)\n", p.ldPreloadPath)

	return adjust
}

// PostCreateContainer is called after a container is created
func (p *PhaseHookPlugin) PostCreateContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) error {
	// Verify injection for target pods
	if pod.Namespace == p.targetNamespace && pod.Labels["type"] == "task" {
		log.Printf("[PhaseHookPlugin] ===== POST-CREATE VERIFICATION =====\n")
		log.Printf("[PhaseHookPlugin] Container ID: %s\n", container.Id)
		log.Printf("[PhaseHookPlugin] Task Name: %s\n", pod.Labels["app"])
		log.Printf("[PhaseHookPlugin] Mode: %s\n", p.mode)

		if p.mode == ModeLDPreload {
			// Verify LD_PRELOAD injection
			hasLdPreload := false
			hasTaskName := false
			for _, env := range container.Env {
				if env == "LD_PRELOAD="+p.ldPreloadPath {
					log.Printf("[PhaseHookPlugin]   ✓ %s\n", env)
					hasLdPreload = true
				} else if env == "TASK_NAME="+pod.Labels["app"] {
					log.Printf("[PhaseHookPlugin]   ✓ %s\n", env)
					hasTaskName = true
				}
			}

			if hasLdPreload && hasTaskName {
				log.Printf("[PhaseHookPlugin] ✓ LD_PRELOAD hook injection CONFIRMED\n")
			} else {
				log.Printf("[PhaseHookPlugin] ✗ WARNING: Hook NOT properly injected!\n")
			}
		} else if p.mode == ModeOCIHook {
			// OCI hook verification is done by runtime
			log.Printf("[PhaseHookPlugin] ✓ OCI startContainer hook registered\n")
		}

		log.Printf("[PhaseHookPlugin] ===================================\n")
	}

	return nil
}

// StartContainer is called when a container is started
func (p *PhaseHookPlugin) StartContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) error {
	return nil
}

// PostStartContainer is called after a container is started
func (p *PhaseHookPlugin) PostStartContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) error {
	return nil
}

// UpdateContainer is called when a container is updated
func (p *PhaseHookPlugin) UpdateContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container, resources *api.LinuxResources) ([]*api.ContainerUpdate, error) {
	return nil, nil
}

// PostUpdateContainer is called after a container is updated
func (p *PhaseHookPlugin) PostUpdateContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) error {
	return nil
}

// StopContainer is called when a container is stopped
func (p *PhaseHookPlugin) StopContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) error {
	return nil
}

// RemoveContainer is called when a container is removed
func (p *PhaseHookPlugin) RemoveContainer(ctx context.Context, pod *api.PodSandbox, container *api.Container) error {
	return nil
}

func main() {
	// Create plugin instance with environment-based configuration
	plugin := NewPhaseHookPlugin()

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
