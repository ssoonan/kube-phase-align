package main

import (
	"context"
	"fmt"
	"os"

	"github.com/sirupsen/logrus"

	"github.com/containerd/nri/pkg/api"
	"github.com/containerd/nri/pkg/stub"
)

const (
	// Plugin name and version
	PluginName = "phase-hook"
	PluginVersion = "1.0.0"

	// Wrapper binary path (host path, mounted into containers)
	DefaultWrapperBinaryPath = "/opt/nri/hooks/phase-wrapper"

	// Target namespace and labels for real-time tasks
	TargetNamespace = "rtacc"
	TargetLabelType = "task"
	TargetLabelApp = "app"

	// Debug flag from environment
	DebugEnv = "PHASE_HOOK_DEBUG"
)

// Config represents the phase hook plugin configuration
type Config struct {
	WrapperBinaryPath string
	TargetNamespace   string
	EnableDebug       bool
}

// PhaseHookPlugin implements NRI plugin for injecting phase alignment hooks
type PhaseHookPlugin struct {
	stub   stub.Stub
	config *Config
	log    *logrus.Logger
}

// Configure is called when the plugin is loaded
// This is where we initialize configuration similar to memory.go
func (p *PhaseHookPlugin) Configure(ctx context.Context, config, runtime, version string) (stub.EventMask, error) {
	// Initialize logger (similar to memory.go)
	p.log.Infof("[PhaseHook] Configured: runtime=%s, version=%s, plugin_version=%s",
		runtime, version, PluginVersion)

	// Apply configuration
	if p.config == nil {
		p.config = &Config{
			WrapperBinaryPath: DefaultWrapperBinaryPath,
			TargetNamespace:   TargetNamespace,
			EnableDebug:       os.Getenv(DebugEnv) != "",
		}
	}

	// Validate wrapper binary exists
	if _, err := os.Stat(p.config.WrapperBinaryPath); os.IsNotExist(err) {
		p.log.Warnf("[PhaseHook] WARNING: Wrapper binary not found at %q: %v",
			p.config.WrapperBinaryPath, err)
	}

	p.log.Debugf("[PhaseHook] Configuration loaded: wrapperPath=%q, namespace=%q, debug=%v",
		p.config.WrapperBinaryPath, p.config.TargetNamespace, p.config.EnableDebug)

	// Return 0 to indicate no specific event mask (uses default handlers)
	return 0, nil
}

// Synchronize is called to synchronize the plugin state
func (p *PhaseHookPlugin) Synchronize(ctx context.Context, pods []*api.PodSandbox, containers []*api.Container) ([]*api.ContainerUpdate, error) {
	p.log.Tracef("[PhaseHook] Synchronizing %d pods and %d containers", len(pods), len(containers))
	return nil, nil
}

// pprintCtr returns unique human readable container name (similar to memory.go)
func pprintPodCtr(pod *api.PodSandbox, ctr *api.Container) string {
	return fmt.Sprintf("%s/%s:%s", pod.GetNamespace(), pod.GetName(), ctr.GetName())
}

// shouldInjectWrapper checks if the container should have wrapper injection
// Returns (shouldInject, taskName, error)
func (p *PhaseHookPlugin) shouldInjectWrapper(pod *api.PodSandbox, ctr *api.Container) (bool, string, error) {
	// Check namespace
	if pod.GetNamespace() != p.config.TargetNamespace {
		p.log.Tracef("[PhaseHook] Pod namespace %q != target %q, skip injection",
			pod.GetNamespace(), p.config.TargetNamespace)
		return false, "", nil
	}

	// Check pod labels for type=task
	labels := pod.GetLabels()
	if labels == nil || labels[TargetLabelType] != TargetLabelType {
		p.log.Tracef("[PhaseHook] Pod labels missing or type != %q, skip injection", TargetLabelType)
		return false, "", nil
	}

	// Extract task name from label
	taskName := labels[TargetLabelApp]
	if taskName == "" {
		p.log.Warnf("[PhaseHook] Pod %s/%s has type=task but missing app label, skip injection",
			pod.GetNamespace(), pod.GetName())
		return false, "", nil
	}

	p.log.Tracef("[PhaseHook] Should inject wrapper for task %q", taskName)
	return true, taskName, nil
}

// CreateContainer is called when a container is created
// This is where we modify process.args to inject phase wrapper (similar to memory.go)
func (p *PhaseHookPlugin) CreateContainer(ctx context.Context, pod *api.PodSandbox, ctr *api.Container) (*api.ContainerAdjustment, []*api.ContainerUpdate, error) {
	ppName := pprintPodCtr(pod, ctr)
	p.log.Tracef("[PhaseHook] CreateContainer %s", ppName)

	// Check if injection is needed
	shouldInject, taskName, err := p.shouldInjectWrapper(pod, ctr)
	if err != nil {
		p.log.Errorf("[PhaseHook] CreateContainer %s: failed to check injection criteria: %v",
			ppName, err)
		return nil, nil, err
	}

	if !shouldInject {
		p.log.Tracef("[PhaseHook] CreateContainer %s: no injection needed", ppName)
		return nil, nil, nil
	}

	// Get original args
	originalArgs := ctr.GetArgs()
	if len(originalArgs) == 0 {
		p.log.Warnf("[PhaseHook] CreateContainer %s: container has no args, skip injection",
			ppName)
		return nil, nil, nil
	}

	p.log.Debugf("[PhaseHook] CreateContainer %s: original args: %v", ppName, originalArgs)

	// Create new args with wrapper prepended
	newArgs := []string{p.config.WrapperBinaryPath, taskName}
	newArgs = append(newArgs, originalArgs...)

	p.log.Infof("[PhaseHook] CreateContainer %s: injecting wrapper for task %q",
		ppName, taskName)

	// Create container adjustment (similar to memory.go)
	ca := &api.ContainerAdjustment{}
	ca.SetArgs(newArgs)

	if p.config.EnableDebug {
		p.log.Infof("[PhaseHook] CreateContainer %s: NEW ARGS: %v", ppName, newArgs)
	}

	return ca, nil, nil
}

// PostCreateContainer is called after a container is created
// Added for debugging/verification (memory.go doesn't have this)
func (p *PhaseHookPlugin) PostCreateContainer(ctx context.Context, pod *api.PodSandbox, ctr *api.Container) error {
	ppName := pprintPodCtr(pod, ctr)

	// Only verify if debug is enabled
	if !p.config.EnableDebug {
		return nil
	}

	shouldInject, taskName, _ := p.shouldInjectWrapper(pod, ctr)
	if !shouldInject {
		return nil
	}

	// Post-create verification: check if adjustment was applied
	currentArgs := ctr.GetArgs()

	p.log.Infof("[PhaseHook] POST-CREATE DEBUG (task=%s): Args=%v", taskName, currentArgs)

	if len(currentArgs) > 0 && currentArgs[0] == p.config.WrapperBinaryPath {
		p.log.Infof("[PhaseHook] ✓ Wrapper injection VERIFIED at PostCreateContainer (%s)", ppName)
	} else {
		p.log.Warnf("[PhaseHook] ✗ WARNING: Wrapper NOT in args at PostCreateContainer (%s)",
			ppName)
		if len(currentArgs) > 0 {
			p.log.Warnf("[PhaseHook]   Args[0]=%q (expected %q)", currentArgs[0], p.config.WrapperBinaryPath)
		}
	}

	return nil
}

// StartContainer is called when a container is started
// Added for debugging/verification
func (p *PhaseHookPlugin) StartContainer(ctx context.Context, pod *api.PodSandbox, ctr *api.Container) error {
	ppName := pprintPodCtr(pod, ctr)

	// Only verify if debug is enabled
	if !p.config.EnableDebug {
		return nil
	}

	shouldInject, taskName, _ := p.shouldInjectWrapper(pod, ctr)
	if !shouldInject {
		return nil
	}

	currentArgs := ctr.GetArgs()

	p.log.Infof("[PhaseHook] START-TIME DEBUG (task=%s): Args=%v", taskName, currentArgs)

	if len(currentArgs) > 0 && currentArgs[0] == p.config.WrapperBinaryPath {
		p.log.Infof("[PhaseHook] ✓ Wrapper injection CONFIRMED at StartContainer (%s)", ppName)
	} else {
		p.log.Errorf("[PhaseHook] ✗ CRITICAL: Wrapper NOT in args at StartContainer (%s)",
			ppName)
		if len(currentArgs) > 0 {
			p.log.Errorf("[PhaseHook]   This means NRI adjustment was NOT applied by runtime!")
			p.log.Errorf("[PhaseHook]   Args[0]=%q (expected %q)", currentArgs[0], p.config.WrapperBinaryPath)
		}
	}

	return nil
}

// onClose handles losing connection to container runtime (similar to memory.go)
func (p *PhaseHookPlugin) onClose() {
	p.log.Infof("[PhaseHook] Connection to the runtime lost, exiting...")
	os.Exit(0)
}

// Stub methods (required by NRI plugin interface but not used)
// Kept minimal to avoid unnecessary logging

func (p *PhaseHookPlugin) RunPodSandbox(ctx context.Context, pod *api.PodSandbox) error {
	p.log.Tracef("[PhaseHook] RunPodSandbox: %s/%s", pod.Namespace, pod.Name)
	return nil
}

func (p *PhaseHookPlugin) StopPodSandbox(ctx context.Context, pod *api.PodSandbox) error {
	p.log.Tracef("[PhaseHook] StopPodSandbox: %s/%s", pod.Namespace, pod.Name)
	return nil
}

func (p *PhaseHookPlugin) RemovePodSandbox(ctx context.Context, pod *api.PodSandbox) error {
	p.log.Tracef("[PhaseHook] RemovePodSandbox: %s/%s", pod.Namespace, pod.Name)
	return nil
}

func (p *PhaseHookPlugin) PostStartContainer(ctx context.Context, pod *api.PodSandbox, ctr *api.Container) error {
	return nil
}

func (p *PhaseHookPlugin) UpdateContainer(ctx context.Context, pod *api.PodSandbox, ctr *api.Container, resources *api.LinuxResources) ([]*api.ContainerUpdate, error) {
	return nil, nil
}

func (p *PhaseHookPlugin) PostUpdateContainer(ctx context.Context, pod *api.PodSandbox, ctr *api.Container) error {
	return nil
}

func (p *PhaseHookPlugin) StopContainer(ctx context.Context, pod *api.PodSandbox, ctr *api.Container) error {
	p.log.Tracef("[PhaseHook] StopContainer: %s", pprintPodCtr(pod, ctr))
	return nil
}

func (p *PhaseHookPlugin) RemoveContainer(ctx context.Context, pod *api.PodSandbox, ctr *api.Container) error {
	p.log.Tracef("[PhaseHook] RemoveContainer: %s", pprintPodCtr(pod, ctr))
	return nil
}

func main() {
	// Initialize logger (similar to memory.go)
	log := logrus.StandardLogger()
	log.SetFormatter(&logrus.TextFormatter{
		PadLevelText: true,
	})

	// Check debug environment variable
	debugEnv := os.Getenv(DebugEnv)
	if debugEnv != "" {
		log.SetLevel(logrus.DebugLevel)
		log.Debugf("[PhaseHook] Debug mode enabled")
	} else {
		log.SetLevel(logrus.InfoLevel)
	}

	// Create plugin instance
	plugin := &PhaseHookPlugin{
		config: &Config{
			WrapperBinaryPath: DefaultWrapperBinaryPath,
			TargetNamespace:   TargetNamespace,
			EnableDebug:       debugEnv != "",
		},
		log: log,
	}

	log.Infof("[PhaseHook] Starting NRI plugin: %s (version %s)", PluginName, PluginVersion)

	// Create NRI stub with options (similar to memory.go)
	opts := []stub.Option{
		stub.WithOnClose(plugin.onClose),
	}

	var err error
	plugin.stub, err = stub.New(plugin, opts...)
	if err != nil {
		log.Fatalf("[PhaseHook] Failed to create NRI plugin stub: %v", err)
	}

	// Run plugin (blocks until shutdown)
	if err := plugin.stub.Run(context.Background()); err != nil {
		log.Errorf("[PhaseHook] Plugin exited with error: %v", err)
		os.Exit(1)
	}

	log.Infof("[PhaseHook] Plugin exited gracefully")
}
