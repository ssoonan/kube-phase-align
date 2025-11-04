# rtacc (Realtime Task Chain Container) - Deployment Guide

## Quick Start

### Docker Compose (Local Development)

```bash
# 1. Build images
./docker/build-images.sh

# 2. Start containers
docker compose -f docker/docker-compose.yml up -d

# 3. Monitor
docker compose -f docker/docker-compose.yml logs -f logger

# 4. Stop
docker compose -f docker/docker-compose.yml down
```

### Kubernetes (Production)

```bash
# 1. Build and push images
./docker/build-images.sh --push

# 2. Update PV hostPath in deployment/k8s/01-config-pv.yaml with actual config path

# 3. Deploy
./deployment/k8s/deploy.sh

# 4. Monitor
kubectl logs -n rtacc logger-<pod-id> -f

# 5. Undeploy
./deployment/k8s/undeploy.sh
```

---

## Architecture

### Single Docker Image

Both deployment methods use the same Docker image `ghcr.io/snu-rtos/rtacc:latest`:
- Contains `main` binary (task-runner)
- Config files mounted at runtime (not embedded)
- Environment variables loaded from `.env` file (Docker) or ConfigMap (K8s)

### Separate Logger Image

Logger server runs as `ghcr.io/snu-rtos/rtacc:logger`:
- Receives UDP logs on port 9999
- Writes CSV files to mounted volume
- Independent of task containers

### Configuration Management

**Config Files** (YAML task definitions):
- Mounted via volume (not embedded in image)
- Docker Compose: bind mount `./config`
- Kubernetes: PersistentVolume at config path

**Environment Variables** (Global):
- Docker Compose: Loaded from `docker/.env`
- Kubernetes: ConfigMap named `global-env`
- Applied to all task containers via `envFrom`

Variables:
```
ARCH=x86
LOGGER_IP=logger
LOGGER_PORT=9999
ENABLE_ASYNC_LOGGING=1
HYPER_PERIOD_MS=6600
SHARED_MEMORY_BASE_PATH=/dev/shm/rtacc
LOG_BASE_PATH=/app/logs
```

### Shared Memory (IPC)

**Lock-free inter-process communication**:
- Docker Compose: tmpfs volume at `/dev/shm/rtacc` (10MB)
- Kubernetes: emptyDir with Memory medium

All task containers mount same volume for atomic data transfer.

---

## File Structure

### Docker Directory

```
docker/
├── Dockerfile              # Task runner image
├── Dockerfile.logger       # Logger image
├── build-images.sh         # Build script (with --push option)
├── docker-compose.yml      # All 11 services (1 logger + 10 tasks)
└── .env                    # Global environment variables
```

### Kubernetes Directory

```
deployment/k8s/
├── 00-namespace.yaml       # rtacc namespace
├── 01-config-pv.yaml       # PersistentVolume for configs
├── 02-config-pvc.yaml      # PersistentVolumeClaim
├── 03-configmap.yaml       # Global environment ConfigMap
├── 04-logger-service.yaml  # Logger service (UDP port 9999)
├── 10-logger-deployment.yaml
├── 20-detection-deployment.yaml
├── 21-sfm-deployment.yaml
├── 22-lane-deployment.yaml
├── 23-lidar-grabber-deployment.yaml
├── 24-canbus-polling-deployment.yaml
├── 25-localization-deployment.yaml
├── 26-ekf-deployment.yaml
├── 27-planner-deployment.yaml
├── 28-dasm-deployment.yaml
├── deploy.sh              # Automated deployment
└── undeploy.sh            # Cleanup script
```

---

## Building Images

### Local Build

```bash
./docker/build-images.sh
```

Creates:
- `ghcr.io/snu-rtos/rtacc:latest` (task runner)
- `ghcr.io/snu-rtos/rtacc:<git-hash>` (task runner with git commit tag)
- `ghcr.io/snu-rtos/rtacc:logger` (logger server)
- `ghcr.io/snu-rtos/rtacc:logger-<git-hash>`

### Build and Push to Registry

```bash
./docker/build-images.sh --push
```

Requires Docker to be logged in to `ghcr.io`.

---

## Docker Compose Deployment

### Setup

1. Config files are read from `./config/` directory (bind mount)
2. Environment variables loaded from `docker/.env`
3. Logs written to `./logs/` directory
4. Shared memory at `/dev/shm/rtacc` (tmpfs)

### Starting

```bash
docker compose -f docker/docker-compose.yml up -d
```

Services:
- **logger**: UDP server port 9999
- **detection**, **sfm**, **lane**, **lidar-grabber**, **canbus-polling**, **dasm** (SOURCE tasks)
- **localization**, **ekf** (MIDDLE tasks)
- **planner** (MIDDLE/SINK task)

### Monitoring

```bash
# All logs
docker compose -f docker/docker-compose.yml logs -f

# Specific service
docker compose -f docker/docker-compose.yml logs -f logger detection

# Status
docker compose -f docker/docker-compose.yml ps
```

### Cleanup

```bash
docker compose -f docker/docker-compose.yml down
docker compose -f docker/docker-compose.yml down -v  # remove volumes too
```

---

## Kubernetes Deployment

### Prerequisites

1. Kubernetes cluster configured (kubectl working)
2. Config files location known (for PV hostPath)

### Configuration

**Update PV hostPath** in `deployment/k8s/01-config-pv.yaml`:

```yaml
spec:
  hostPath:
    path: /path/to/actual/config/directory  # Change this
```

Example: `/home/user/rtacc-config-pvc`

### Deployment

```bash
./deployment/k8s/deploy.sh
```

Steps:
1. Creates namespace `rtacc`
2. Creates PV/PVC for config files
3. Creates ConfigMap with global env variables
4. Creates logger service and deployment
5. Creates all task deployments
6. Waits for pods to become ready

### Monitoring

```bash
# Watch pods
kubectl get pods -n rtacc -w

# View logs
kubectl logs -n rtacc logger-<pod-id>
kubectl logs -n rtacc logger-<pod-id> -f  # follow

# Describe pod (troubleshooting)
kubectl describe pod -n rtacc <pod-name>

# Check resources
kubectl top pods -n rtacc
```

### Cleanup

```bash
./deployment/k8s/undeploy.sh
```

Removes all resources:
- Deployments
- Services
- PVC, PV
- ConfigMaps
- Namespace

---

## Task Chain Topology

```
Chain 1 (LiDAR):
  lidar-grabber → localization → ekf → planner → dasm

Chain 2 (CANBUS):
  canbus-polling → localization → ekf → planner → dasm

Chain 3 (SFM):
  sfm → planner → dasm

Chain 4 (Lane):
  lane → planner → dasm

Chain 5 (Detection):
  detection → planner → dasm
```

---

## Environment Variables

Global environment variables (applied to all task containers):

| Variable | Default | Description |
|----------|---------|-------------|
| `ARCH` | x86 | CPU architecture (x86, aadp, agx-orin, rpi4) |
| `LOGGER_IP` | logger | Logger server hostname/IP |
| `LOGGER_PORT` | 9999 | UDP log port |
| `ENABLE_ASYNC_LOGGING` | 1 | Enable UDP logging |
| `HYPER_PERIOD_MS` | 6600 | Task synchronization period (ms) |
| `SHARED_MEMORY_BASE_PATH` | /dev/shm/rtacc | SHM directory |
| `LOG_BASE_PATH` | /app/logs | Log directory (inside container) |

**Modifying environment**:

Docker Compose:
```bash
# Edit docker/.env
ARCH=agx-orin
HYPER_PERIOD_MS=5000
```

Kubernetes:
```bash
# Edit deployment/k8s/03-configmap.yaml
kubectl edit configmap global-env -n rtacc
kubectl rollout restart deployment --all -n rtacc
```

---

## Configuration Files

Task behavior defined in YAML configs:

```
config/tasks/
├── detection.yaml
├── sfm.yaml
├── lane.yaml
├── lidar-grabber.yaml
├── canbus-polling.yaml
├── localization.yaml
├── ekf.yaml
├── planner.yaml
└── dasm.yaml
```

Each defines:
- Task period (ms)
- Task type (SOURCE, MIDDLE, SINK)
- Chain ID
- I/O sizes
- Execution phases (CPU/GPU with cycle counts per architecture)

**Adding new task**:
1. Create `config/tasks/newtask.yaml`
2. Docker: Will be mounted automatically
3. K8s: Update PV path, task will be found automatically

---

## Troubleshooting

### Docker Compose

**Logger not receiving logs**:
```bash
docker compose -f docker/docker-compose.yml exec detection ping logger
docker compose -f docker/docker-compose.yml exec detection nc -u logger 9999 < /dev/null
```

**SHM not shared**:
```bash
docker compose -f docker/docker-compose.yml exec detection mount | grep shm
docker compose -f docker/docker-compose.yml exec detection ls -la /dev/shm/rtacc/
```

### Kubernetes

**Pods not starting**:
```bash
kubectl describe pod -n rtacc <pod-name>
kubectl logs -n rtacc <pod-name> --previous
```

**Logger not receiving logs**:
```bash
# Test DNS
kubectl exec -n rtacc <task-pod> -- nslookup logger

# Test UDP connectivity
kubectl exec -n rtacc <task-pod> -- nc -u logger 9999 < /dev/null
```

**PVC stuck pending**:
- Check PV exists: `kubectl get pv`
- Check PV hostPath is accessible: `ssh <node> ls -la /path/to/config`
- Recreate: `./deployment/k8s/undeploy.sh && ./deployment/k8s/deploy.sh`

---

## References

- [CONTAINERIZATION.md](CONTAINERIZATION.md) - Architecture details
- [CLAUDE.md](CLAUDE.md) - Task chain specification
- `config/tasks/*.yaml` - Task configurations
- `docker/.env` - Build-time environment
