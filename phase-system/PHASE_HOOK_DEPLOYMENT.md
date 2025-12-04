# Phase Hook Deployment Guide

## Overview

This guide explains how to deploy the NRI-based phase alignment hook system that moves phase daemon queries from application code to OCI container hooks.

## Architecture

```
┌─────────────────────────────────────────────────────────┐
│ Container Lifecycle                                     │
├─────────────────────────────────────────────────────────┤
│ 1. Container Creation (epsilon_c - not controlled)     │
│ 2. [OCI startContainer Hook] ← Phase Alignment         │
│    - Query phase daemon                                 │
│    - Sleep until T0 - epsilon_t                         │
│ 3. execve(application) - Init takes epsilon_t           │
│ 4. First Job @ T0                                       │
└─────────────────────────────────────────────────────────┘
```

## Prerequisites

- K3s cluster with NRI enabled
- Phase daemon running (`/dev/shm/rtacc/phase-daemon.sock`)
- Root access on nodes

## Components

1. **NRI Plugin** (`01-nri-phase-hook`): Injects OCI hooks into rtacc namespace containers
2. **Hook Binary** (`phase-alignment-hook`): Queries phase daemon and sleeps until T0-epsilon_t
3. **ConfigMap Updates**: Task init latency values and USE_PHASE_DAEMON=0

## Build Instructions

### 1. Build Hook Binary

```bash
cd phase-system/hooks
./build-hook.sh
```

This creates a static binary: `hooks/phase-alignment-hook`

### 2. Build NRI Plugin

```bash
cd phase-system
./build-phase-hook-plugin.sh
```

This creates: `01-nri-phase-hook`

## Deployment Steps

### Step 1: Deploy Hook Binary to Nodes

```bash
# Copy to all nodes (adjust for multi-node cluster)
sudo mkdir -p /opt/nri/hooks
sudo cp phase-system/hooks/phase-alignment-hook /opt/nri/hooks/
sudo chmod +x /opt/nri/hooks/phase-alignment-hook

# Verify
ls -lh /opt/nri/hooks/phase-alignment-hook
```

### Step 2: Deploy NRI Plugin

```bash
# Copy to NRI plugins directory
sudo mkdir -p /opt/nri/plugins
sudo cp phase-system/01-nri-phase-hook /opt/nri/plugins/
sudo chmod +x /opt/nri/plugins/01-nri-phase-hook

# Verify
ls -lh /opt/nri/plugins/01-nri-phase-hook
```

### Step 3: Apply ConfigMap Updates

```bash
# Apply updated ConfigMaps
kubectl apply -f deployment/k8s/03-configmap.yaml
kubectl apply -f deployment/k8s/08-phase-daemon-configmap.yaml

# Verify
kubectl get configmap -n rtacc global-env -o yaml | grep USE_PHASE_DAEMON
# Should show: USE_PHASE_DAEMON: "0"

kubectl get configmap -n rtacc phase-offsets -o yaml | grep init-latency
# Should show init-latency entries for all tasks
```

### Step 4: Restart K3s

```bash
# Restart k3s to load NRI plugin
sudo systemctl restart k3s

# Wait for k3s to be ready
kubectl get nodes

# Check NRI plugin logs
sudo journalctl -u k3s -f | grep PhaseHookPlugin
```

Expected output:
```
[PhaseHookPlugin] Configured: runtime=containerd, version=...
[PhaseHookPlugin] Starting NRI plugin: phase-hook
```

### Step 5: Deploy Test Pod

```bash
# Deploy a test task (e.g., detection)
kubectl apply -f deployment/k8s/20-detection-deployment.yaml

# Watch logs
kubectl logs -n rtacc -l app=detection -f
```

## Verification

### 1. Check Hook Injection

```bash
# Monitor k3s logs for hook injection
sudo journalctl -u k3s -f | grep -E "PhaseHookPlugin|phase-alignment-hook"
```

Expected output:
```
[PhaseHookPlugin] Creating container: ... in pod ... (namespace: rtacc)
[PhaseHookPlugin] Injecting phase alignment hook for task: detection
[PhaseHookPlugin] Successfully injected hook for task detection
```

### 2. Verify Hook Execution

Check container logs for hook output:

```bash
# Hook logs appear before application starts
kubectl logs -n rtacc <pod-name> --previous 2>&1 | grep "Phase Hook"
```

Expected output:
```
[Phase Hook] Starting phase alignment for task: detection
[Phase Hook] Received T0 from phase daemon: 12345.678901234 (sec.nsec)
[Phase Hook] Task init latency (epsilon_t): 500 microseconds
[Phase Hook] Sleeping until: 12345.678401234 (T0 - epsilon_t)
[Phase Hook] Phase alignment complete for task detection (T0=12345.678901234)
```

### 3. Verify Phase Daemon Communication

```bash
# Check phase daemon logs
kubectl logs -n rtacc -l app=phase-daemon -f
```

Expected output:
```
[Phase Daemon] Received request for task: detection
[Phase Daemon] Task detection: T0 = 12345.678901234 (sec.nsec)
```

### 4. Verify Application Behavior

```bash
# Application should NOT query phase daemon
kubectl logs -n rtacc <pod-name> | grep "USE_PHASE_DAEMON"
```

Expected: No output (or logs showing USE_PHASE_DAEMON=0)

## Troubleshooting

### Issue: NRI Plugin Not Loading

**Symptoms**: No PhaseHookPlugin logs in journalctl

**Solutions**:
```bash
# 1. Check NRI is enabled in k3s
sudo cat /var/lib/rancher/k3s/agent/etc/containerd/config.toml | grep nri

# 2. Verify plugin file permissions
ls -l /opt/nri/plugins/01-nri-phase-hook
# Should be executable

# 3. Check for plugin errors
sudo journalctl -u k3s --since "5 minutes ago" | grep -i error
```

### Issue: Hook Binary Not Found

**Symptoms**: Container fails to start with "hook not found" error

**Solutions**:
```bash
# 1. Verify hook binary exists on ALL nodes
sudo ls -lh /opt/nri/hooks/phase-alignment-hook

# 2. Check file permissions
sudo chmod +x /opt/nri/hooks/phase-alignment-hook

# 3. Verify static binary (no external dependencies)
ldd /opt/nri/hooks/phase-alignment-hook
# Should say "not a dynamic executable"
```

### Issue: Phase Daemon Connection Failed

**Symptoms**: Hook reports "failed to connect to phase daemon"

**Solutions**:
```bash
# 1. Check phase daemon is running
kubectl get pods -n rtacc -l app=phase-daemon

# 2. Verify socket exists on host
sudo ls -l /dev/shm/rtacc/phase-daemon.sock

# 3. Check phase daemon logs
kubectl logs -n rtacc -l app=phase-daemon
```

### Issue: Container Starts Too Early/Late

**Symptoms**: Tasks miss deadlines despite hook

**Solutions**:
```bash
# 1. Verify init-latency values in ConfigMap
kubectl get configmap -n rtacc phase-offsets -o yaml | grep -A 1 "init-latency"

# 2. Measure actual init time (add debug logs)
# 3. Adjust {task-name}.init-latency values accordingly
```

## Performance Considerations

1. **Hook Overhead**: ~1-5ms (UDS communication + sleep setup)
2. **Precision**: ±100μs (depends on system load)
3. **Timeout**: 30 seconds (configurable in nri_phase_hook.go)

## Rollback Procedure

If issues occur, rollback to application-based phase alignment:

```bash
# 1. Set USE_PHASE_DAEMON back to 1
kubectl patch configmap -n rtacc global-env -p '{"data":{"USE_PHASE_DAEMON":"1"}}'

# 2. Restart affected pods
kubectl rollout restart deployment -n rtacc <deployment-name>

# 3. (Optional) Remove NRI plugin
sudo rm /opt/nri/plugins/01-nri-phase-hook
sudo systemctl restart k3s
```

## File Locations

- **NRI Plugin**: `/opt/nri/plugins/01-nri-phase-hook`
- **Hook Binary**: `/opt/nri/hooks/phase-alignment-hook`
- **Phase Daemon Socket**: `/dev/shm/rtacc/phase-daemon.sock`
- **K3s Logs**: `journalctl -u k3s`
- **ConfigMaps**:
  - `rtacc/global-env` (USE_PHASE_DAEMON)
  - `rtacc/phase-offsets` (init-latency values)

## Next Steps

1. Fine-tune epsilon_t values per task (measure actual init time)
2. Add metrics/monitoring for hook execution time
3. Consider DaemonSet-based deployment for multi-node clusters
4. Implement ConfigMap-based epsilon_t (instead of env var)

## References

- **Design Doc**: `phase-system/CLAUDE.md`
- **Implementation Plan**: `.claude/plans/proud-napping-hearth.md`
- **Phase Daemon**: `phase-system/cmd/daemon/main.go`
- **NRI Plugin**: `phase-system/nri_phase_hook.go`
- **Hook Binary**: `phase-system/hooks/phase-alignment-hook.go`
