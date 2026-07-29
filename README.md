# kube-phase-align

> Non-intrusive phase alignment for containerized periodic real-time workloads on Kubernetes.

Software-defined vehicles (SDVs) and robots increasingly decompose sensing,
localization, planning, and control into independently deployable containers.
These components are often periodic: the timing relationship between their
releases affects when fresh sensor data reaches the final actuator-facing
component. Kubernetes makes deployment repeatable, but it does not make
application release timing deterministic.

> **Terminology**
>
> A **task** is a periodic unit of real-time computation, and a **job** is one
> execution of that task. In this repository, the workload model is
> **one task = one real-time execution thread = one process = one container**.
> A task's **phase** is the configured release time of its first job relative to
> a common time origin.

## Problem: Container startup changes application timing

A Pod does not become an executing application in one atomic step. Its request
passes through asynchronous control-plane watches and queues, node
reconciliation, container-runtime setup, and application initialization. API
load, scheduler and kubelet queueing, image and filesystem state, cgroup setup,
and node contention make the duration of each stage variable.

```mermaid
sequenceDiagram
    actor U as User / deployment controller
    participant A as API server
    participant D as Control-plane database
    participant S as Scheduler
    participant K as Worker-node kubelet
    participant R as Container runtime
    participant T as Task process

    U->>A: Create Pod
    A->>D: Persist desired state
    D-->>S: Notify unscheduled Pod
    S->>A: Bind Pod to a node
    Note over A,S: Variable scheduling latency
    A-->>K: Notify Pod assigned to this node
    K->>R: Reconcile Pod and request container creation
    Note over K,R: Variable kubelet reconciliation latency
    R->>R: Prepare image, filesystem, namespaces, and cgroups
    Note over R: Variable container creation latency
    R->>T: Start process
    T->>T: Dynamic loading and application initialization
    Note over T: Variable task initialization latency
    T-->>K: Application begins periodic execution
```

The total variation shifts each task's first release and therefore changes the
relative phases among cooperating containers. Identical manifests and task
periods can consequently produce different end-to-end timing after every
deployment.

The following CDF shows 100 launches of one Ubuntu 24.04 container on K3s on an
automotive HPC platform.

![Container startup-latency distribution](docs/assets/Picture1.png)

## Result: Deterministic end-to-end latency across deployments

The proposed task-level hook waits until variable startup work has passed, then
aligns the next release to a shared monotonic-time grid. From the second job
onward, cooperating tasks retain their configured relative phases across
deployments.

| Deployment path | Alignment point | Role in the evaluation |
|---|---|---|
| Vanilla K3s | None | Uncontrolled baseline |
| Container-level hook | OCI `startContainer` | Naive comparison before application initialization |
| Task-level hook | First periodic wait after the first job | Proposed alignment point |

The run-level maximum end-to-end latency is widely distributed without
alignment, remains variable with the container-level hook, and converges to the
configured timing under the task-level hook.

![End-to-end latency across repeated deployments](docs/assets/Picture2.png)

## Architecture

![Phase-alignment system architecture](docs/assets/Picture3.png)

| Component | Responsibility |
|---|---|
| NRI phase-hook plugin | Identifies task containers and modifies their OCI configuration without rebuilding their images |
| Phase-aligning interposer | Hooks the task's periodic wait boundary and applies the aligned release time |
| Phase Daemon | Caches per-task phase and period values and returns the next aligned release over a Unix-domain socket |
| NRI core-binding plugin | Converts each Pod's `core-id` annotation into a container cpuset |
| C++ benchmark | Models periodic sensing-to-processing workloads and records task and end-to-end timing |
| Experiment tooling | Recreates deployments, collects CSV logs, and compares run-level latency distributions |

The current implementation runs priority-based tasks with `SCHED_FIFO` and
interposes the first
`clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, ...)` after the first job. The
same task-boundary design can be extended to deadline-based periodic tasks: an
interposer for the first `sched_yield()` boundary under `SCHED_DEADLINE` can
request the same aligned release and establish the phase before normal
deadline-periodic execution continues. This is an extension path, not an
implemented scheduler mode in the current repository.

For the injection lifecycle, component internals, and why a task-level boundary
is used instead of `StartContainer`, see the
[Phase system documentation](phase-system/README.md).

## Repository map

| Path | Contents |
|---|---|
| [`phase-system/`](phase-system/) | NRI plugins, Phase Daemon, and task-level interposer |
| [`benchmark/`](benchmark/) | WATERS-based C++ periodic workload and shared-memory communication |
| [`deployment/`](deployment/) | Container images and Kubernetes manifests |
| [`experiments/`](experiments/) | Native/Kubernetes runners and result analysis |
| [`scripts/setup/`](scripts/setup/) | Real-time host setup and workload calibration |

## Scope and limitations

- The evaluation models one vehicle or robot computer as one Kubernetes worker
  node. Task communication uses file-backed `mmap()` over a host `tmpfs`, so it
  is limited to containers on that node. Multi-node deployment requires an
  additional communication model and is future work.
- The benchmark deliberately uses the one-task/one-process/one-container model;
  applications with multi-threaded executors require an explicit mapping from
  callbacks or threads to phase-controlled release boundaries.
- GPU phases do not execute GPU kernels. They sleep for the duration derived
  from the configured GPU ticks and frequency.
- The current hook requires periodic `SCHED_FIFO` code to expose its release
  boundary through absolute `clock_nanosleep()`. Applications using another
  periodic API need a corresponding interposer; `sched_yield()` under
  `SCHED_DEADLINE` is the planned equivalent.

## Running the project

Build and validate the workload first with the
[benchmark guide](benchmark/README.md#build-and-run). Then follow the
[Phase system guide](phase-system/README.md#build-deploy-and-verify) to build the
hook, deploy the NRI plugins and daemon, and run the three comparison modes.

## Project report

The motivation, design, and full experimental methodology are documented in
[Kubernetes-Based Phase Alignment Framework for Deterministic End-to-End Latency](<0220 Kubernetes-Based Phase Alignment Framework for Deterministic End-To-End Latency.pdf>).
