# NRI-based Phase Hook System

## Overview

This system implements **phase alignment for real-time containers** using NRI (Node Resource Interface) hooks, moving phase synchronization logic **out of application code** and into the container runtime.

### Architecture

```
┌─────────────────────────────────────────────────────────────┐
│ Container Lifecycle                                         │
└─────────────────────────────────────────────────────────────┘
    │
    ├─ Container Creation (namespace, cgroup, rootfs mount)
    │  ← epsilon_c (NOT controlled, already happened)
    │
    ├─ [OCI startContainer Hook] ← **CONTROL POINT**
    │  │
    │  ├─ phase-alignment-hook queries phase daemon
    │  ├─ Receives T0 (target activation time)
    │  ├─ Sleeps until T0 - epsilon_t
    │  └─ Exits
    │
    ├─ execve(application binary)
    │  ← epsilon_t (application initialization)
    │
    └─ First Job Activation @ T0
```

### Key Benefits

1. **Application-agnostic**: Works with ANY real-time container, no code changes needed
2. **Precise timing**: Controls activation time at container startup, before application init
3. **Pluggable**: NRI-based, easy to deploy/update without modifying Kubernetes/containerd

---

## Components

### 1. NRI Plugin (`nri_phase_hook.go`)
- **Location**: `phase-system/nri_phase_hook.go`
- **Role**: Injects OCI `startContainer` hook into containers in `rtacc` namespace
- **Deploy to**: `/opt/nri/plugins/01-nri-phase-hook`

### 2. Hook Binary (`phase-alignment-hook.go`)
- **Location**: `phase-system/hooks/phase-alignment-hook.go`
- **Role**: Queries phase daemon, sleeps until T0 - epsilon_t
- **Deploy to**: `/opt/nri/hooks/phase-alignment-hook`

### 3. ConfigMap Updates
- **08-phase-daemon-configmap.yaml**: Added `.init-latency` entries (epsilon_t values)
- **03-configmap.yaml**: Set `USE_PHASE_DAEMON=0` (app doesn't call phase daemon)

---

## Build Instructions

### Build Hook Binary
```bash
cd phase-system/hooks
./build-hook.sh
```

Output: `phase-system/hooks/phase-alignment-hook` (static binary)

### Build NRI Plugin
```bash
cd phase-system
./build-phase-hook-plugin.sh
```

Output: `phase-system/01-nri-phase-hook`

---

## Deployment Instructions

### 1. Deploy Hook Binary
```bash
sudo mkdir -p /opt/nri/hooks
sudo cp phase-system/hooks/phase-alignment-hook /opt/nri/hooks/
sudo chmod +x /opt/nri/hooks/phase-alignment-hook
```

### 2. Deploy NRI Plugin
```bash
sudo mkdir -p /opt/nri/plugins
sudo cp phase-system/01-nri-phase-hook /opt/nri/plugins/
```

### 3. Restart K3s
```bash
sudo systemctl restart k3s
```

### 4. Apply ConfigMap Updates
```bash
kubectl apply -f deployment/k8s/03-configmap.yaml
kubectl apply -f deployment/k8s/08-phase-daemon-configmap.yaml
```

---

## Verification

### 1. Check NRI Plugin is Loaded
```bash
journalctl -u k3s -f | grep PhaseHookPlugin
```

Expected output:
```
[PhaseHookPlugin] Starting NRI plugin: phase-hook
[PhaseHookPlugin] Configured: runtime=containerd, version=...
```

### 2. Deploy Test Pod
```bash
kubectl apply -f deployment/k8s/20-detection-deployment.yaml
```

### 3. Check Hook Execution
```bash
journalctl -u k3s -f | grep "Phase Hook"
```

Expected output:
```
[Phase Hook] Starting phase alignment for task: detection
[Phase Hook] Received T0 from phase daemon: 1234567890.123456789
[Phase Hook] Task init latency (epsilon_t): 500 microseconds
[Phase Hook] Sleeping until: 1234567890.123456289 (T0 - epsilon_t)
[Phase Hook] Phase alignment complete for task detection
```

### 4. Verify Phase Daemon Communication
```bash
# In phase daemon logs
kubectl logs -n rtacc deployment/phase-daemon -f
```

Expected:
```
Received request for task: detection
Task detection: T0 = 1234567890.123456789 (sec.nsec)
```

### 5. Verify Application Doesn't Call Phase Daemon
```bash
# Application logs should NOT show queryPhaseDaemon calls
kubectl logs -n rtacc deployment/detection
```

Should see: Task starts immediately without phase daemon query

---

## Configuration

### epsilon_t (Task Initialization Latency)

Currently configured in `08-phase-daemon-configmap.yaml`:

```yaml
detection.init-latency: "500"  # microseconds
lidar-grabber.init-latency: "500"
# ... etc
```

**How to measure**:
1. Run task without hook, measure time from execve to SCHED_FIFO setup
2. Update ConfigMap with measured value
3. Restart pods: `kubectl rollout restart deployment/<task-name>`

**Alternative (per-pod override)**:
Set environment variable in pod spec:
```yaml
env:
  - name: TASK_INIT_LATENCY_US
    value: "750"  # Override ConfigMap value
```

---

## Troubleshooting

### Hook Not Executed

**Symptom**: Container starts but no hook logs

**Check**:
1. NRI plugin loaded: `ls /opt/nri/plugins/`
2. Hook binary exists: `ls -l /opt/nri/hooks/phase-alignment-hook`
3. K3s NRI enabled: `grep nri /etc/rancher/k3s/config.yaml`
4. Pod namespace is `rtacc`

### Phase Daemon Connection Failed

**Symptom**: `ERROR: Phase daemon query failed: failed to connect`

**Check**:
1. Phase daemon running: `kubectl get pods -n rtacc | grep phase-daemon`
2. Socket path exists: `ls -l /dev/shm/rtacc/phase-daemon.sock`
3. Hook has access to hostPath: Check pod's volume mounts

### Container Takes Too Long to Start

**Symptom**: Container stuck in `ContainerCreating` for >30s

**Reason**: Hook timeout (default 30s)

**Fix**: Increase timeout in `nri_phase_hook.go`:
```go
Timeout: int32Ptr(60),  // Increase to 60 seconds
```

---

## Performance Impact

### Overhead Analysis

| Component | Latency | When |
|-----------|---------|------|
| NRI plugin hook injection | ~1ms | Container creation |
| Hook binary startup | ~10ms | Before execve |
| Phase daemon UDS query | ~500μs | In hook |
| clock_nanosleep | 0 (blocks) | In hook |
| **Total overhead** | ~11ms | Per container start |

**Impact**: Negligible - only happens once per container lifecycle

---

## Future Enhancements

1. **DaemonSet Deployment**: Auto-deploy hook binary to all nodes
2. **ConfigMap-based epsilon_t**: Hook queries ConfigMap directly (no env var needed)
3. **Metrics**: Export hook timing via Prometheus
4. **Multi-namespace Support**: Configurable target namespaces
5. **Fallback Mode**: Use environment offset if phase daemon unavailable

---

## Files

```
phase-system/
├── nri_phase_hook.go              # NRI plugin (injects hooks)
├── hooks/
│   ├── phase-alignment-hook.go    # Hook binary (queries daemon, sleeps)
│   └── build-hook.sh              # Build hook binary
├── build-phase-hook-plugin.sh     # Build NRI plugin
└── README_PHASE_HOOK.md           # This file

deployment/k8s/
├── 03-configmap.yaml              # MODIFIED: USE_PHASE_DAEMON=0
└── 08-phase-daemon-configmap.yaml # MODIFIED: Added .init-latency entries
```

---

## References

- **NRI Specification**: https://github.com/containerd/nri
- **OCI Runtime Hooks**: https://github.com/opencontainers/runtime-spec/blob/main/config.md#posix-platform-hooks
- **Phase Daemon Protocol**: See `phase-system/pkg/protocol/types.go`
