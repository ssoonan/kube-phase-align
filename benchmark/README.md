# C++ task-chain benchmark

This directory contains the WATERS 2019-based periodic task-chain workload used
to validate phase alignment. It is intentionally separate from the infrastructure
implementation: the same unmodified task binary runs with or without the Phase
System. At the workload abstraction level, one task maps to one real-time
execution thread, one process, and one container.

## Benchmark model

One `main` binary reads a task YAML file and runs as a `SOURCE`, `MIDDLE`, or
`SINK` task. Tasks use `SCHED_FIFO` and `CLOCK_MONOTONIC` absolute-time releases.
The first job runs immediately; later jobs follow the periodic schedule. This is
why the Phase System can align the first absolute sleep and control the second
and later releases.

```mermaid
flowchart LR
    YAML[Task YAML and hardware.yaml] --> RUNNER[TaskRunner]
    RUNNER --> SCHED[FIFO absolute-time scheduler]
    SCHED --> WORK[Source / Middle / Sink workload]
    WORK --> SHM[(Shared memory)]
    WORK --> LOGGER[Async UDP logger]
    LOGGER --> CSV[CSV logs]
```

The implemented scheduler is `SCHED_FIFO`, whose post-job boundary is an
absolute `clock_nanosleep()`. The phase-alignment design can be extended to a
`SCHED_DEADLINE` runtime by interposing its first post-job `sched_yield()`,
aligning that boundary through the same Phase Daemon protocol, and then
continuing normal deadline-periodic execution. `SCHED_DEADLINE` support is not
implemented or evaluated in this benchmark.

## Shared-memory communication

Each producer owns one file under `SHARED_MEMORY_PATH` (default:
`/dev/shm/rtacc/<task-name>`). The file resides in the node's `tmpfs` and is
mapped into producer and consumer address spaces with
`mmap(..., MAP_SHARED, ...)`. In Kubernetes, a `hostPath`-backed PV/PVC exposes
the node's `/dev/shm/rtacc` directory to every task container. This preserves
container IPC-namespace isolation while allowing the containers to map the same
RAM-backed file.

Each shared-memory region uses this layout:

```text
[atomic current_idx][buffer_size][buffer 0][buffer 1]
```

Communication is lock-free under the benchmark's implicit communication model:
one producer and one consumer access a region only at their defined job
boundaries.

```mermaid
sequenceDiagram
    participant P as Producer task
    participant I as Atomic current_idx
    participant B as Double-buffered mmap region
    participant C as Consumer task

    P->>I: Load active index
    P->>B: Write complete message to inactive buffer
    P->>P: Release fence
    P->>I: Publish new index with release store
    C->>I: Load current index with acquire semantics
    C->>B: Read the published active buffer
```

The producer never writes the currently published buffer: it copies the next
message into the opposite buffer and publishes the new index only after the
write is complete. The consumer acquires that index and reads the corresponding
buffer without taking a mutex. Middle and sink tasks can map several independent
input regions; each input still follows the same one-producer/one-consumer
contract.

This transport is single-node only. File-backed `mmap()` cannot communicate
between worker nodes, and the `hostPath` volume is local to one node. A
multi-node or distributed deployment therefore needs an additional transport
model and is left as future work.

### Task-chain data

Every shared-memory message carries a task header and accumulated chain
metadata. A sink uses the source timestamp and its completion time to record
end-to-end latency.

```text
[TaskHeader: 36 B][AccumulatedChain: 16 B × N][application payload]
```

`outputs.size` must include this metadata as well as the application payload.
The main task graph includes the following chains:

| Chain | Path |
|---:|---|
| 1 | `lidar-grabber → localization → ekf → planner → dasm` |
| 2 | `canbus-polling → localization → ekf → planner → dasm` |
| 3 | `sfm → planner → dasm` |
| 4 | `lane → planner → dasm` |
| 5 | `detection → planner → dasm` |

## Configuration

Task definitions live in [`config/tasks/`](config/tasks/). A minimal source task
looks like this:

```yaml
task:
  name: "example-source"
  type: "SOURCE"                  # SOURCE | MIDDLE | SINK
  period_ms: 33
  chainId: [3]

communication:
  method: "SHM"
  outputs:
    size: 24576                    # includes header and chain metadata

runtime:
  execution_phases:
    - name: "preprocessing"
      type: "CPU"                 # CPU | GPU
      ticks:
        - arch: "aadp"
          ticks: 3503268
```

`SOURCE` tasks define outputs, `MIDDLE` tasks define inputs and outputs, and
`SINK` tasks define inputs. A middle or sink task inherits chain identity from
the received metadata, so it can propagate multiple upstream chains.

[`config/hardware.yaml`](config/hardware.yaml) maps an architecture to CPU/GPU
frequencies and `avg_cycles_per_loop`. CPU work is a calibrated busy loop; GPU
work models a duration with a relative sleep and does not execute a real GPU
kernel. The selected `ARCH` determines which `ticks` entry is used.

## Scope

- The benchmark models one vehicle or robot computer as one Kubernetes node.
- It uses one task execution thread, process, and container per workload task.
- Shared memory is the only active task-to-task transport and does not cross
  nodes.
- GPU phases model timing by sleeping; they do not submit GPU work.
- Only the `SCHED_FIFO` scheduler and its absolute `clock_nanosleep()` release
  boundary are implemented. Other periodic runtimes require an interposer for
  their corresponding post-job boundary.

## Output and interpretation

The logger emits `individual_task_<task>.csv`, `middle_task_<task>.csv`, and
`e2e_chain_<id>.csv`. The phase-alignment metric is the run-level maximum data
age:

```text
MDA[run, chain] = max(e2e_latency_us in that run and chain)
```

Exclude the first job from phase-alignment analysis because it is deliberately
not aligned. `response_time_us` measures one task's release-to-completion time;
`e2e_latency_us` measures source release to sink completion. They diverge under
contention or preemption.

## Build and run

Run every command in this section from the repository root. Build the benchmark:

```bash
cmake -S benchmark -B build -DCMAKE_BUILD_TYPE=Production
cmake --build build -j
```

Run the logger in one terminal:

```bash
./build/logger-server --port 9999 --log-path logs/
```

Run the native task set from the repository root in another terminal:

```bash
sudo ./experiments/native/run_all_tasks.sh --arch x86
```

Useful runtime settings are `ARCH` (default `aadp`), `SHARED_MEMORY_PATH`
(default `/dev/shm/rtacc`), `LOGGER_IP`, `LOGGER_PORT`, and `LOG_BASE_PATH`.
The native runner supports task phase configuration in
[`config/task_phases.conf`](config/task_phases.conf).

For reliable timing, pin workloads appropriately, grant the permissions needed
for `SCHED_FIFO`, and fix the CPU governor. On ARM64, calibrate
`avg_cycles_per_loop` before interpreting YAML ticks as execution time:

```bash
sudo ./scripts/setup/rtacc-realtime-setup.sh --arch aadp
./scripts/setup/calibrate_avg_cycles_per_loop.sh --arch aadp --core 3
```

For container images and Kubernetes experiments, return to the
[repository overview](../README.md) and [Phase system](../phase-system/README.md).
