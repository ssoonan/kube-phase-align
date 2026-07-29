# Phase system

This directory implements the task-level alignment described in the repository
[overview](../README.md). It turns a configured task phase into an effective
application release phase after a container has started.

## Architecture

```mermaid
flowchart LR
    subgraph Configuration
        STATIC[Phase ConfigMap] --> DAEMON[Phase Daemon]
    end
    subgraph Worker node
        KUBELET[kubelet / containerd] --> NRI[NRI phase-hook plugin]
        NRI -->|mount library; set LD_PRELOAD and TASK_NAME| TASK[Periodic task container]
        DAEMON -->|UDS: phase and period| HOOK[clock_nanosleep interposer]
        TASK -->|first absolute sleep| HOOK
        HOOK -->|aligned second and later releases| TASK
        CORE[NRI core-binding plugin] -->|cpuset from core-id| TASK
    end
```

The Phase Daemon watches the `phase-offsets` ConfigMap and serves phase data over
a Unix-domain socket. For task *i*, it returns the next aligned release time:

```text
T0 = ceil(now / period_i) * period_i + phase_i
```

The implementation uses `CLOCK_MONOTONIC`; phase values are microseconds and
period values are milliseconds. The socket is
`/dev/shm/rtacc/phase-daemon.sock`.

### Components

| Component | Responsibility | Status |
|---|---|---|
| `cmd/nri-phase-hook` | Selects task Pods and injects the library, `LD_PRELOAD`, and `TASK_NAME` | Active |
| `hooks/libphase_hook.c` | Interposes `clock_nanosleep(TIMER_ABSTIME)` and applies the release offset | Active |
| `hooks/phase_daemon_client.*` | Requests an aligned time and performs `timespec` calculations | Active |
| `cmd/daemon`, `pkg/protocol` | Caches ConfigMap values and answers Unix-domain socket requests | Active |
| `cmd/nri-core-binding` | Applies the Pod `core-id` annotation to the container cpuset | Active |
| `hooks/legacy/oci_hook_main.c` | Container-level `startContainer` comparison hook | Comparison only |
| `api`, `internal/controller`, `pkg/phase`, `config` | Prototype Kubebuilder path for future automatic phase calculation | Retained, not deployed |

The standard deployment uses static values from
[`deployment/k8s/08-phase-daemon-configmap.yaml`](../deployment/k8s/08-phase-daemon-configmap.yaml).
The theoretical task-chain phase calculation is not implemented as part of the
active system, and the retained prototype controller is not deployed. This path
is an extension point for implementing and validating the intended calculation
from CRD task metadata and writing the resulting phase and period values to the
ConfigMap consumed by the daemon.

### How the NRI plugin and hook are deployed

The NRI plugins are themselves containerized and deployed once per worker node
by the `nri-phase-hook` DaemonSet. The image contains both Go NRI plugin
binaries and the compiled interposer. An init container copies only the hook
artifacts from the image to the node's `/opt/nri/hooks` through a `hostPath`
volume. The main phase-hook container and the core-binding sidecar remain inside
the DaemonSet Pod and communicate with containerd through the host NRI socket.

When containerd asks the phase-hook plugin to create a labelled task container,
the plugin adds `LD_PRELOAD` and `TASK_NAME` to its OCI configuration and
requests a read-only bind mount from the node's hook path to the same path in the
task container. The dynamic loader can then load the interposer even though the
original task image does not contain it.

```mermaid
flowchart LR
    subgraph DS["nri-phase-hook DaemonSet Pod (one per node)"]
        IMAGE["NRI image<br/>plugins + hook artifacts"]
        INIT["install-hook<br/>init container"]
        PHASE["phase-hook<br/>NRI plugin container"]
        CORE["core-binding<br/>NRI plugin sidecar"]
        IMAGE --> INIT
        IMAGE --> PHASE
        IMAGE --> CORE
    end

    INIT -->|copy through hostPath| HOSTHOOK["Node filesystem<br/>/opt/nri/hooks/libphase_hook.so"]
    PHASE <-->|CreateContainer over mounted socket| NRISOCK["Node NRI socket<br/>/var/run/nri/nri.sock"]
    CORE <--> NRISOCK
    NRISOCK <--> RUNTIME["containerd"]
    PHASE -->|add LD_PRELOAD, TASK_NAME,<br/>and read-only bind mount| RUNTIME
    HOSTHOOK -->|bind mount requested in OCI config| TASK["Task container<br/>/opt/nri/hooks/libphase_hook.so"]
    RUNTIME --> TASK
    TASK <-->|UDS request| DAEMON["Phase Daemon"]
```

This two-step copy-and-mount path is necessary because the NRI plugin is
containerized, while the bind-mount source used by the node's container runtime
must exist in the node filesystem.

### Release sequence

1. The NRI plugin injects the hook into a Pod labelled `type=task`.
2. The task process runs its first job and deferred initialization normally.
3. On the first absolute sleep request, the interposer asks the daemon for `T0`.
4. The task wakes for its second job at `T0`; later absolute sleeps retain the
   same offset from the application's original schedule.

## Why task-level hooking

### Why `StartContainer` is not enough

`StartContainer` is a container lifecycle event, not an application release
event. Process execution, dynamic loading, runtime initialization, and work done
before the periodic loop still occur after that event. Their variable duration
reintroduces phase error between the container hook and the first task release.
The OCI hook is therefore retained as a comparison path, not as the proposed
alignment mechanism.

### Why the first sleep after the first job is the right hook point

The benchmark's first job starts immediately. By its first absolute sleep,
startup and deferred initialization have already happened, while the application
has not yet committed to its second periodic release. Aligning that sleep places
the second and all later jobs on the configured global grid without modifying the
task code. Analysis must exclude the first, intentionally unaligned job.

The active implementation requires a periodic `SCHED_FIFO` application that
uses `clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, ...)`. The design is tied
to the post-job release boundary rather than to that one API: a future
`SCHED_DEADLINE` path can interpose the first `sched_yield()` boundary, obtain
the same aligned `T0`, and then allow normal deadline-periodic releases to
continue. That path is not implemented or evaluated here. The benchmark-specific
timing and message model are documented in [Benchmark](../benchmark/README.md).

## Source layout

```text
phase-system/
├── cmd/                 Phase Daemon and NRI plugins
├── hooks/               Active interposer and daemon client
├── hooks/legacy/        OCI comparison and archived prototypes
├── pkg/protocol/        C/Go Unix-domain socket protocol
├── api/, internal/      Retained Kubebuilder controller path
├── config/              CRD/RBAC/controller manifests
└── deployment/docker/   NRI and daemon image definitions
```

Kubernetes manifests are canonically located in [`../deployment/k8s/`](../deployment/k8s/).
The legacy hook inventory is in [`hooks/legacy/README.md`](hooks/legacy/README.md).

## Build, deploy, and verify

Run every command in this section from the repository root, not from inside
`phase-system/`.

Build the active hook:

```bash
make -C phase-system/hooks clean all
```

Build the OCI comparison hook when needed:

```bash
make -C phase-system/hooks legacy-oci-hook
```

Compile and test the self-contained active Go packages:

```bash
go -C phase-system test ./pkg/... ./cmd/...
```

The retained Kubebuilder controller suite also requires Kubernetes envtest
binaries. Its Make target installs those assets before running the suite:

```bash
make -C phase-system test
```

Build ARM64 images locally and import them into K3s:

```bash
sudo ./phase-system/deployment/docker/build-images.sh --target all --arch arm64 --no-push
sudo docker save -o /tmp/kube-phase-images.tar ghcr.io/snu-rtos/rtacc:nri ghcr.io/snu-rtos/rtacc:phase-daemon
sudo k3s ctr images import /tmp/kube-phase-images.tar
```

See the [phase-system image guide](deployment/README.md) for individual image
targets and architecture options.

Deploy the system:

```bash
./deployment/k8s/deploy-setup.sh --enable-nri --enable-phase-daemon
```

A task Pod needs `type=task` and `app=<task-name>` labels. Set the optional CPU
binding through the Pod-template annotation `core-id: "3"`.

Verify injection and daemon health:

```bash
kubectl logs -n rtacc daemonset/nri-phase-hook -c nri-phase-hook
kubectl logs -n rtacc daemonset/phase-daemon
kubectl exec -n rtacc deploy/sfm -- sh -c 'printf "LD_PRELOAD=%s TASK_NAME=%s\\n" "$LD_PRELOAD" "$TASK_NAME"'
```

### Run comparison experiments

Use the Kubernetes runner to compare the baseline, container-level hook, and
proposed task-level hook. Start with a small number of repetitions:

```bash
# Baseline
./experiments/k8s/run_k8s_experiments.sh --scenario 1 --nums 3 --arch aadp --mode vanilla

# Container-level comparison
./experiments/k8s/run_k8s_experiments.sh --scenario 1 --nums 3 --arch aadp --mode phase --hook-mode oci-hook

# Proposed task-level alignment
./experiments/k8s/run_k8s_experiments.sh --scenario 1 --nums 3 --arch aadp --mode phase --hook-mode ld-preload
```

`scenario 1` recreates task and logger Deployments for every run; `scenario 2`
also restarts the K3s cluster between runs. Results are written under
`experiments/experiment_<timestamp>_<mode>_<hook>_<arch>/`. Compare run-level
MDA distributions with:

```bash
python experiments/analysis/chain_comparison_analysis.py \
  experiments/<vanilla> \
  experiments/<legacy-oci-hook> \
  experiments/<proposed-ld-preload>
```

Use `--profile chain3` for a four-core functional check; the default `full`
profile targets the complete task set. For native benchmark execution, see
[Benchmark](../benchmark/README.md).
