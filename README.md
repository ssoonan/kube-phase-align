# kube-phase-align

> **Non-Intrusive Phase Alignment for Real-Time Task Chains on Kubernetes**

`kube-phase-align`은 Kubernetes에서 실행되는 주기적 real-time task chain의
phase를 애플리케이션 수정 없이 정렬하고, 반복 배포에서 발생하는
end-to-end latency 변동을 평가하기 위한 연구 프로토타입입니다.

Kubernetes는 Pod와 container를 비결정적인 시각에 시작하므로 같은 workload와
주기를 사용해도 task 사이의 상대 phase가 배포마다 달라질 수 있습니다. 이
repository의 제안 방식은 NRI(Node Resource Interface)로 task container에 
Phase-Aligning Interposer를 `LD_PRELOAD`로 주입하고, 첫 job의
`clock_nanosleep(TIMER_ABSTIME)`을 hooking 하여 두 번째 job부터 release를 공통 시간
grid에 맞춥니다. WATERS 2019 Challenge를 기반으로 C++ task runtime으로 이를 검증했습니다.

## 핵심 아이디어

```mermaid
flowchart LR
    CM[Phase offsets<br/>ConfigMap] -->|watch| DAEMON[Phase Daemon]
    KUBELET[kubelet / containerd] --> NRI[NRI plugin]
    NRI -->|mount hook library<br/>set LD_PRELOAD + TASK_NAME| TASK[Periodic task container]
    TASK -->|first absolute sleep| HOOK[clock_nanosleep interposer]
    HOOK <-->|task name / aligned T0<br/>Unix domain socket| DAEMON
    HOOK -->|second and later releases<br/>on the phase grid| TASK
```

1. Task의 첫 job은 container가 준비되는 즉시 실행됩니다.
2. NRI가 task source나 task image를 변경하지 않고 interposer와 환경변수를
   container에 주입합니다.
3. Interposer은 첫 clock_nanosleep 요청 시 Phase Daemon에서 task의 period와 phase를
   받아 다음 정렬 시각 `T0`를 계산합니다.
4. 두 번째 job부터 기존 주기를 유지한 채 절대 phase에 정렬합니다.

Phase Daemon의 현재 기준식은 다음과 같습니다.

```text
T0 = ceil(now / period_i) * period_i + phase_i
```

## 시스템 구성

| 구성 요소 | 역할 |
|---|---|
| C++ benchmark runtime | WATERS 2019 기반 SOURCE/MIDDLE/SINK task를 `SCHED_FIFO` 주기로 실행 |
| NRI phase hook | 대상 Pod를 식별하고 hook library, `LD_PRELOAD`, `TASK_NAME`을 주입 |
| `libphase_hook.so` | `clock_nanosleep(TIMER_ABSTIME)`을 interpose하여 release 시각 보정 |
| Phase Daemon | ConfigMap의 task별 phase/period를 cache하고 UDS로 정렬 시각 제공 |
| NRI core-binding plugin | Pod annotation의 `core-id`를 container cpuset에 반영 |
| Logger와 분석 도구 | task/E2E latency를 CSV로 수집하고 run별 maximum data age(MDA)를 비교 |

현재 기본 배포는
[`deployment/k8s/08-phase-daemon-configmap.yaml`](deployment/k8s/08-phase-daemon-configmap.yaml)의
정적 phase/period 값을 사용합니다. `phase-system/api`,
`phase-system/internal/controller`, `phase-system/pkg/phase`의 Kubebuilder 경로는
CRD metadata로 phase를 자동 계산하기 위한 확장 지점이며 기본 배포에는 포함되지
않습니다.

## 저장소 구조

```text
benchmark/          C++ real-time task runtime, task/hardware/phase 설정
deployment/docker/  Benchmark와 logger container image, Docker Compose
deployment/k8s/     K3s/Kubernetes 리소스와 배포 스크립트
phase-system/       NRI plugins, LD_PRELOAD hook, Phase Daemon, controller 확장점
experiments/        Native/Kubernetes 반복 실행과 결과 분석 도구
scripts/setup/      CPU governor와 real-time host 환경 설정
```

Phase system 내부 구현과 active/retained 구성 요소의 구분은
[`phase-system/README.md`](phase-system/README.md)를 참고하세요.

## C++ benchmark

Phase system의 대상 workload는 WATERS 2019 task set을 바탕으로 만든 C++ periodic
task-chain benchmark입니다. 하나의 `main` binary가 task YAML을 읽어 `SOURCE`,
`MIDDLE`, `SINK` 중 하나로 동작하므로, task를 추가하거나 chain을 바꿀 때 C++
코드를 복제할 필요가 없습니다. YAML의 period, 통신량, CPU/GPU workload tick만
바꾸면 새 workload 구성을 만들 수 있습니다.

```mermaid
flowchart LR
    YAML[task YAML + hardware.yaml] --> CFG[TaskConfig]
    CFG --> RUNNER[TaskRunner]
    RUNNER --> SCHED[FIFO scheduler<br/>absolute-time periodic release]
    RUNNER --> WORK[Source / Middle / Sink workload]
    WORK --> SHM[(SHARED_MEMORY_PATH<br/>/dev/shm/rtacc)]
    WORK --> UDP[async UDP logger]
    UDP --> CSV[logger-server CSV]
```

각 task process는 `SCHED_FIFO`와 `CLOCK_MONOTONIC` absolute-time sleep을 사용합니다.
첫 job은 기본적으로 즉시 실행되고, communicator/logger의 초기화도 이 첫 job에서
deferred 방식으로 수행됩니다. 이후 job은 첫 release를 기준으로 한 absolute
periodic schedule을 따릅니다. 따라서 LD_PRELOAD phase hook은 첫 absolute sleep을
두 번째 job의 release 경계로 사용합니다.

Task 간 데이터는 `SHARED_MEMORY_PATH`(기본 `/dev/shm/rtacc`)의 shared memory로
전달합니다. 각 메시지에는 source의 timestamp와 누적 chain metadata가 들어가며,
중간 task는 input의 metadata를 병합해 다음 task로 보냅니다. 최종 sink `dasm`은
source timestamp와 자신의 completion time으로 chain별 E2E latency를 기록합니다.

메시지의 wire layout은 아래와 같습니다. `outputs.size`는 application payload만이
아니라 이 metadata까지 포함하는 전체 buffer 크기여야 합니다.

```text
[TaskHeader: 36 B][AccumulatedChain: 16 B × N][application payload]
```

`TaskHeader`에는 current task ID, sequence number, task timestamp, chain 수가,
각 `AccumulatedChain`에는 chain ID와 source start time이 들어갑니다. 이 source
start time이 sink에서 `e2e_latency_us`를 계산하는 기준입니다.

### 기본 task graph

| Chain | 경로 |
|---:|---|
| 1 | `lidar-grabber -> localization -> ekf -> planner -> dasm` |
| 2 | `canbus-polling -> localization -> ekf -> planner -> dasm` |
| 3 | `sfm -> planner -> dasm` |
| 4 | `lane -> planner -> dasm` |
| 5 | `detection -> planner -> dasm` |

- `SOURCE`: 입력 없이 chain 시작
- `MIDDLE`: 입력의 chain metadata를 병합하고 다음 task로 전달
- `SINK`: chain 시작 시각을 바탕으로 E2E latency 기록

`planner`와 `dasm`처럼 여러 upstream chain을 받는 task는 하나의 process에서 각
input이 들고 있는 chain metadata를 함께 전달/기록합니다. 즉 chain별 CSV의 한 row는
task process 하나의 단순 실행 시간이 아니라, 해당 source job에서 sink completion까지
추적한 data age입니다.

### YAML로 workload 만들기

Task 정의는 [`benchmark/config/tasks`](benchmark/config/tasks)에 있으며, 구성 형식은
다음과 같습니다.

```yaml
task:
  name: "example-source"
  type: "SOURCE"                  # SOURCE | MIDDLE | SINK
  period_ms: 33
  chainId: [3]

communication:
  method: "SHM"                    # 현재 구현은 SHM
  outputs:
    size: 24576                     # header와 chain metadata를 포함한 bytes

runtime:
  execution_phases:
    - name: "preprocessing"
      type: "CPU"                  # CPU | GPU
      ticks:
        - arch: "aadp"
          ticks: 3503268
```

- `SOURCE`는 `outputs.size`가 필요하고, `MIDDLE`은 `inputs`와 `outputs.size`가 모두
  필요하며, `SINK`는 `inputs`만 필요합니다. 각 input은 `source_task`와 전달 buffer의
  `size`를 지정합니다.
- `chainId`는 source가 시작하는 chain ID입니다. Middle/Sink는 input message의
  metadata를 읽으므로 여러 chain을 자동으로 이어 받을 수 있습니다.
- `execution_phases`는 순서대로 실행됩니다. `CPU` phase는 busy loop, `GPU` phase는
  configured GPU clock을 기준으로 한 relative sleep으로 모델링합니다. GPU 연산을
  실제로 수행하는 구현은 아닙니다.
- YAML의 `ticks`는 architecture별로 독립적입니다. `ARCH=aadp`이면 `aadp` entry만
  선택되며 해당 architecture entry가 없으면 그 phase는 실행하지 않습니다.

새 task/chain을 추가할 때는 YAML을 만든 뒤, native 전체 실행 대상이면
`experiments/native/run_all_tasks.sh`의 `TASK_CONFIGS`에 등록합니다. Kubernetes
실험 대상이면 해당 Deployment manifest의 config mount, `app=<task-name>` label,
그리고 필요한 input/output SHM 경로도 함께 추가해야 합니다.

### Timing model과 hardware 설정

[`benchmark/config/hardware.yaml`](benchmark/config/hardware.yaml)은 architecture별
CPU/GPU frequency와 `avg_cycles_per_loop`를 정의합니다. CPU workload의 loop 수는
`round(ticks / avg_cycles_per_loop)`로 계산되고, 내부의 고정 assembly sequence를
반복합니다. 그러므로 target machine에서는 CPU governor를 고정한 상태에서 이 값을
보정해야 YAML tick이 의도한 execution time에 대응합니다. GPU phase는
`ticks / gpu_frequency_hz`만큼 sleep하여 duration을 모델링합니다.

#### `avg_cycles_per_loop` 보정

ARM64 target에서는 [`scripts/setup/calibrate_avg_cycles_per_loop.sh`](scripts/setup/calibrate_avg_cycles_per_loop.sh)가
benchmark의 `Utils::delay_cycles()`와 **동일한** 8 `add` + 8 `sub` AArch64 loop body를
반복 측정합니다. 가능한 경우 `perf_event_open`의 hardware CPU-cycle counter를 사용하고,
권한이 없으면 `hardware.yaml`의 고정 CPU frequency를 이용한 시간 기반 측정으로
fallback합니다. governor를 먼저 고정하고, workload에 사용하지 않을 core 하나에
pinning해 실행하세요.

```bash
sudo ./scripts/setup/rtacc-realtime-setup.sh --arch aadp
./scripts/setup/calibrate_avg_cycles_per_loop.sh --arch aadp --core 3
```

출력의 다음 값을 해당 architecture의 `benchmark/config/hardware.yaml`에 반영합니다.

```text
[calibrate] hardware.yaml: avg_cycles_per_loop: 16.123456
```

기본값은 sample 14회, 각 100,000,000 loop이며, 정렬 후 최저/최고 2개씩을 버린
trimmed mean입니다. 짧은 확인은 `--loops`, `--samples`, `--trim`으로 조절할 수
있지만, 실제 tick 보정에는 기본값 또는 그 이상의 측정량을 권장합니다. 이 helper는
현재 `a.c`의 `standard_code_arm`을 기준으로 하므로 AArch64에서만 빌드됩니다.

Benchmark에서 기록하는 `response_time_us`는 task가 실제 release된 시점부터
completion까지이고, `e2e_latency_us`는 source release부터 sink completion까지입니다.
CPU를 충분히 분리해 scheduling interference를 제거하면 task response time은 workload
execution time에 가까워집니다. 반대로 core contention이나 preemption이 있으면 둘은
같지 않으며, 이는 phase 정렬 효과와 구분해서 해석해야 합니다.

### Runtime 환경변수와 출력

| 변수 | 기본값 | 의미 |
|---|---|---|
| `ARCH` | `aadp` | YAML `ticks`와 hardware profile 선택 |
| `SHARED_MEMORY_PATH` | `/dev/shm/rtacc` | task 간 SHM namespace |
| `SCHED_TYPE` | `fifo` | 현재 구현된 scheduler는 `fifo`뿐이며 다른 값은 실패 |
| `LOGGER_IP`, `LOGGER_PORT` | `127.0.0.1`, `9999` | UDP logger endpoint |
| `LOG_BASE_PATH` | `logs/` | logger-server CSV output directory |
| `OFFSET_FOR_PHASE_MS` | `-1.0` | native 실행에서의 첫 release phase; 음수면 즉시 시작 |
| `HYPER_PERIOD_MS` | `6600` | launcher/legacy native phase 실험의 공통 설정 |

`logger-server`는 `individual_task_<task>.csv`, `middle_task_<task>.csv`,
`e2e_chain_<id>.csv`를 생성합니다. 이 중 phase 실험의 주 지표는 마지막 파일의
`e2e_latency_us`입니다. Native launcher는
[`experiments/native/run_all_tasks.sh`](experiments/native/run_all_tasks.sh)에서 task를
모두 실행하며 `--phase-file`과 `--pinning` 옵션도 제공합니다.

## 실험 모드

| Runner 설정 | Phase system | 정렬 지점 | 목적 |
|---|---:|---|---|
| `--mode vanilla` | off | 없음 | 무보정 baseline |
| `--mode phase --hook-mode oci-hook` | on | OCI `startContainer` | container-level legacy 비교군 |
| `--mode phase --hook-mode ld-preload` | on | 첫 absolute `clock_nanosleep` | 제안 방식 |
| `--mode in-phase` | on, phase=0 | 선택한 hook | injection과 정렬 경로 진단 |

`phase` mode는 phase를 실행 중 자동 계산한다는 의미가 아닙니다. 현재는 phase
ConfigMap에 기록된 값을 사용하며, 필요한 offset은 실험 전에 해당 manifest에
설정해야 합니다.

## 빠른 시작

### 1. Native benchmark 빌드와 실행

```bash
cmake -S benchmark -B build -DCMAKE_BUILD_TYPE=Production
cmake --build build -j

./build/logger-server --port 9999 --log-path logs/
sudo ./experiments/native/run_all_tasks.sh --arch x86
```

Native 실행은 C++ benchmark와 logging을 먼저 확인하기 위한 경로입니다. Task별
수동 offset은
[`benchmark/config/task_phases.conf`](benchmark/config/task_phases.conf)에서
설정할 수 있습니다.

### 2. K3s용 image 빌드와 import

아래 예시는 ARM64 단일 node에서 registry push 없이 local image를 사용하는
경우입니다.

```bash
sudo ./deployment/docker/build-images.sh --arch arm64 --no-push
sudo ./phase-system/deployment/docker/build-images.sh \
  --target all --arch arm64 --no-push

sudo docker save -o /tmp/kube-phase-images.tar \
  ghcr.io/snu-rtos/rtacc:latest \
  ghcr.io/snu-rtos/rtacc:logger \
  ghcr.io/snu-rtos/rtacc:nri \
  ghcr.io/snu-rtos/rtacc:phase-daemon
sudo k3s ctr images import /tmp/kube-phase-images.tar
```

AMD64에서는 두 build 명령의 `--arch arm64`를 `--arch amd64`로 바꿉니다.

### 3. 반복 실험

K3s의 NRI plugin이 활성화되어 있고 `kubectl`로 cluster에 접근할 수 있어야
합니다. 먼저 작은 반복 횟수로 세 경로를 확인하세요.

```bash
# Baseline
./experiments/k8s/run_k8s_experiments.sh \
  --scenario 1 --nums 3 --arch aadp --mode vanilla

# Container-level comparison
./experiments/k8s/run_k8s_experiments.sh \
  --scenario 1 --nums 3 --arch aadp \
  --mode phase --hook-mode oci-hook

# Proposed task-level alignment
./experiments/k8s/run_k8s_experiments.sh \
  --scenario 1 --nums 3 --arch aadp \
  --mode phase --hook-mode ld-preload
```

`--scenario 1`은 매 run마다 task/logger Deployment를 새로 생성하여 startup
차이를 관찰합니다. `--scenario 2`는 각 run 사이에 K3s cluster를 재시작합니다.
논문 규모의 실험은 모든 Pod가 준비된 뒤 120초 동안 측정하며 configuration별
100회 반복하는 것을 기준으로 합니다.

K8s runner 자체는 일반 사용자 `kubectl` context로 실행하며 `sudo`가 필요하지
않습니다. host CPU governor/RT policy를 별도로 조정해야 할 때만
`--setup-host-rt`을 명시합니다. 4-core RPi에서 injection을 기능 검증할 때는
full profile 대신 다음처럼 Chain 3 전용 profile을 사용합니다.

```bash
./experiments/k8s/run_k8s_experiments.sh \
  --scenario 1 --nums 3 --duration 15 --arch aadp \
  --profile chain3 --mode phase --hook-mode ld-preload
```

`chain3` profile은 `logger=0`, `sfm=1`, `planner=2`, `dasm=3`으로 pinning하며,
AADP의 full-chain 실험 기본값인 `full` profile을 변경하지 않습니다.

## 결과와 분석

Kubernetes 반복 실험 결과는 다음과 같이 저장됩니다.

```text
experiments/experiment_<timestamp>_<mode>_<hook>_<arch>/
└── scenario1_run_<N>/
    ├── e2e_chain_<id>.csv
    ├── individual_task_<task>.csv
    ├── pod_status.txt
    └── k8s_events.txt
```

이 프로젝트의 주요 비교 단위는 개별 E2E sample의 전체 분산이 아니라, 각
deployment run에서 관측한 chain별 maximum data age입니다.

```text
MDA[r, k] = max(e2e_latency_us in run r for chain k)
```

첫 job은 phase-aligned 상태가 아니므로 분석에서 제외합니다. 세 configuration의
run별 MDA 분포는 다음 명령으로 비교합니다.

```bash
python experiments/analysis/chain_comparison_analysis.py \
  experiments/<vanilla> \
  experiments/<legacy-oci-hook> \
  experiments/<proposed-ld-preload>
```

분석 결과는 기본적으로 `data/chain_comparison/`에 생성됩니다. 핵심 지표는
chain별 maximum의 표준편차와 범위이며, 제안 방식은 반복 deployment 사이에서
이 분포를 좁히는 것을 목표로 합니다.

## 주요 설정

| 설정 | 위치 또는 기본값 |
|---|---|
| Task phase/period | `deployment/k8s/08-phase-daemon-configmap.yaml` |
| Hook mode | `deployment/k8s/12-nri-phase-hook-configmap.yaml` |
| Task label | `type=task`, `app=<task-name>` |
| Core binding | Pod template annotation `core-id` |
| Phase Daemon socket | `/dev/shm/rtacc/phase-daemon.sock` |
| Hook library | `/opt/nri/hooks/libphase_hook.so` |
| Shared memory | `/dev/shm/rtacc` |
| Logger | UDP `9999`, CSV output |

## 제약 사항

- 제안 hook은 `CLOCK_MONOTONIC` 기반
  `clock_nanosleep(TIMER_ABSTIME)`을 사용하는 주기 task를 대상으로 합니다.
- Benchmark의 `SCHED_FIFO`와 CPU affinity 설정에는 일반적으로 root 권한 또는
  대응 capability가 필요합니다.
- 안정적인 timing 비교를 위해 CPU frequency governor를 `performance`로
  고정해야 합니다.
- 기본 core map은 9개 task와 logger를 위한 다중 core target을 전제로 합니다.
  4-core 장치에서는 task subset과 core assignment를 별도로 구성해야 합니다.
- 현재 task communicator는 shared memory 구현만 활성화되어 있습니다.

## 추가 문서

- [Phase system architecture and internals](phase-system/README.md)
- [Phase-system image build](phase-system/deployment/README.md)
- [Task configurations](benchmark/config/tasks)
- [Kubernetes manifests](deployment/k8s)
- [Experiment and analysis scripts](experiments)
