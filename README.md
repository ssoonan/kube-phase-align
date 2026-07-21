# TaskRunner (WATERS2019 C++ Runtime)

WATERS 2019 체인 워크로드를 **주기 기반(real-time) C++ task**로 실행하기 위한 런타임입니다.  
이 문서는 `phase-system`(K8s/컨트롤 플레인) 설명은 제외하고, **현재 `benchmark/src/` 코드 기준 task chain 구성/실행 방법**에 집중합니다.

## 리포지토리 구성

```text
benchmark/       C++ runtime, CMake, task/hardware/phase YAML
deployment/      Docker image 정의와 Kubernetes 매니페스트
phase-system/    LD_PRELOAD hook, NRI plugin/daemon, CRD/controller (Kubebuilder)
experiments/     native, k8s, analysis 실행·분석 도구
scripts/setup/   호스트의 real-time 환경 설정 도구
```

`phase-system`의 Kubebuilder 트리는 CRD 기반 task metadata 수집과 phase 계산을 위한 확장 지점이므로 유지합니다. 현재 NRI 기반 주입 경로와는 별개로 발전시킬 수 있습니다.

## 1. 핵심 개념

- 단일 실행 파일(`build/main`)이 task YAML에 따라 다른 task로 동작합니다.
- Task 타입은 3가지입니다.
  - `SOURCE`: 입력 없음, 출력 생성
  - `MIDDLE`: 입력 수신 + 출력 생성
  - `SINK`: 입력 수신, 출력 없음(E2E 로깅)
- 각 task는 `SCHED_FIFO` 기반 주기 실행(`period_ms`)을 수행합니다.
- Task 간 데이터 전달은 현재 `SHM`(공유 메모리)로 구현되어 있습니다.

## 2. 현재 체인 토폴로지 (`benchmark/config` 기준)

- Chain 1: `lidar-grabber -> localization -> ekf -> planner -> dasm`
- Chain 2: `canbus-polling -> localization -> ekf -> planner -> dasm`
- Chain 3: `sfm -> planner -> dasm`
- Chain 4: `lane -> planner -> dasm`
- Chain 5: `detection -> planner -> dasm`

> 참고: 현재 `planner`는 `MIDDLE`, 최종 `SINK`는 `dasm`입니다.

## 3. 아키텍처 구조 (`benchmark/src/`)

- `benchmark/src/main.cpp`
  - `TaskRunner` 생성/초기화/실행 진입점
- `benchmark/src/core/TaskRunner.*`
  - 설정 로드, scheduler/workload/communicator/logger 조립, 메인 루프 실행
  - 첫 cycle에서 communicator/logger를 지연 초기화(deferred init)
- `benchmark/src/core/TaskFactory.*`
  - 타입 문자열 기반 구현체 팩토리
- `benchmark/src/schedulers/FIFOScheduler.*`
  - `SCHED_FIFO` 설정 + 주기 sleep(`clock_nanosleep`, absolute time)
- `benchmark/src/workloads/*Workload.*`
  - SOURCE/MIDDLE/SINK 타입별 실행 로직
- `benchmark/src/communicators/SHMCommunicator.*`
  - `/dev/shm` double-buffer lock-free 통신
- `benchmark/src/loggers/AsyncLogger.*`
  - UDP 비동기 로깅 + 실패 시 파일 fallback
- `benchmark/src/logger_server.cpp`
  - UDP 로그 수신 후 CSV 저장

## 4. 데이터 프로토콜

Task 간 payload는 아래 레이아웃입니다.

```text
[TaskHeader (36B)][AccumulatedChain x N (16B each)][Task payload]
```

- `TaskHeader`
  - `current_task_id`, `payload_size`, `sequence_number`, `timestamp`, `num_chains`
- `AccumulatedChain`
  - `chain_id`, `start_time`

### 체인 전파 방식

- `SOURCE`
  - `num_chains=1`로 시작하고 자신의 `chainId[0]`를 기록
- `MIDDLE`
  - 모든 input의 `AccumulatedChain`을 수집해 output header/body로 재구성
- `SINK`
  - 수집한 chain들의 `start_time`을 기준으로 E2E latency 로깅

## 5. 설정 파일

### 5.1 Task YAML (`benchmark/config/tasks/*.yaml`)

```yaml
task:
  name: "detection"
  type: "SOURCE"           # SOURCE | MIDDLE | SINK
  period_ms: 200
  chainId: [5]

communication:
  method: "SHM"
  inputs:                  # MIDDLE/SINK만
    - source_task: "ekf"
      size: 5120
  outputs:                 # SOURCE/MIDDLE만
    size: 768000

runtime:
  execution_phases:
    - name: "preprocessing"
      type: "CPU"          # CPU | GPU
      ticks:
        - arch: "x86"
          ticks: 6354526
```

### 5.2 Hardware YAML (`benchmark/config/hardware.yaml`)

- 아키텍처별 `cpu_frequency_hz`, `gpu_frequency_hz`, `avg_cycles_per_loop` 정의
- workload 실행 시 `ticks -> 지연 시간` 변환에 사용

## 6. 빌드

```bash
cmake -S benchmark -B build -DCMAKE_BUILD_TYPE=Production
cmake --build build -j
```

생성 바이너리:
- `build/main`
- `build/logger-server`

디버그 빌드:

```bash
cmake -S benchmark -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
```

## 7. 실행 방법

### 7.1 기본 환경 변수

- `ARCH` (default: `aadp`)
- `LOGGER_IP` (default: `127.0.0.1`)
- `LOGGER_PORT` (default: `9999`)
- `LOG_BASE_PATH` (default: `logs/`)
- `ENABLE_ASYNC_LOGGING` (default: `1`)
- `SCHED_TYPE` (현재 `fifo` 사용)
- `HYPER_PERIOD_MS` (default: `6600`)
- `OFFSET_FOR_PHASE_MS` (default: `-1.0`)
- `SHARED_MEMORY_PATH` (default: `/dev/shm/rtacc`)

> 중요: SHM 경로는 현재 코드 기준 `SHARED_MEMORY_PATH`를 사용합니다.
> 중요: `OFFSET_FOR_PHASE_MS < 0`이면 첫 job은 즉시 시작합니다.
> 중요: `ARCH` 값은 `benchmark/config/hardware.yaml`의 `architectures`에 정의된 키 중 하나여야 합니다.

### 7.2 Logger 서버 실행

```bash
./build/logger-server --port 9999 --log-path logs/
```

### 7.3 단일 task 실행

```bash
sudo env ARCH=x86 LOG_BASE_PATH=logs/ ./build/main benchmark/config/tasks/detection.yaml
```

### 7.4 전체 task 실행

```bash
sudo ./experiments/native/run_all_tasks.sh --arch aadp
# 해당 스크립트를 통해 7.1의 환경 변수 주입
```

자주 쓰는 옵션:
- `--debug`
- `--no-logger`
- `--duration N`
- `--phase-file <path>`
- `--pinning`

task별 phase는 `benchmark/config/task_phases.conf`에서 설정합니다.

```bash
# 기본 파일 사용
sudo ./experiments/native/run_all_tasks.sh --arch aadp

# 사용자 파일 사용
sudo ./experiments/native/run_all_tasks.sh --arch aadp --phase-file benchmark/config/task_phases.conf
```

`task_phases.conf` 형식:

```text
# task=offset_ms
planner=3.5
ekf=1.0
detection=-1.0
```

### 7.5 `--arch`와 새 아키텍처 추가

- `--arch <값>`은 `benchmark/config/hardware.yaml`의 `architectures` 항목 중 하나를 사용해야 합니다.
  - 예: `aadp`, `x86`, `agx-orin`, `rpi4`
- 새 아키텍처를 추가하려면 아래를 모두 반영해야 합니다.
  1. `benchmark/config/hardware.yaml`에 새 architecture(`cpu_frequency_hz`, `gpu_frequency_hz`, `avg_cycles_per_loop`) 추가
  2. `benchmark/config/tasks/*.yaml`의 각 `runtime.execution_phases[].ticks`에 해당 architecture의 `ticks` 추가
- 즉, 하드웨어 스펙만 추가하면 끝이 아니라, 각 task의 phase tick도 아키텍처별로 같이 정의되어야 정상 시뮬레이션이 됩니다.

## 8. 로그 산출물

`sudo ./experiments/native/run_all_tasks.sh --arch aadp` 실행 결과는 기본적으로 `logs/` 폴더에 저장됩니다.

- 프로세스 stdout/stderr 로그
  - `logs/logger-server.log`
  - `logs/<task-name>.log`

### UDP logger-server 사용 시 (`ENABLE_ASYNC_LOGGING=1`)

- `logs/individual_task_<task>.csv`
- `logs/middle_task_<task>.csv`
- `logs/e2e_chain_<chain_id>.csv`

### 파일 fallback 모드

- `logs/individual_response_chain_<id>.txt`
- `logs/middle_response_chain_<id>.txt`
- `logs/e2e_response_chain_<id>.txt`

## 9. Python 분석 (그래프 생성)

실행 로그를 기준으로 그래프를 생성하려면:

```bash
python experiments/analysis/run_analysis.py
```

기본적으로 `logs/`(및 `logs/docker`, `logs/k8s`가 있으면 함께)를 분석하고, 결과 그래프는 `data/` 하위 폴더에 저장됩니다.

### 9.1 venv 및 라이브러리 설치

```bash
python3 -m venv venv
source venv/bin/activate
pip install --upgrade pip
pip install pandas matplotlib numpy seaborn
```

## 10. 새 체인/태스크 추가 절차

1. `benchmark/config/tasks/<new-task>.yaml` 추가
2. `task.type`에 맞춰 통신 정의
   - SOURCE: `outputs.size`
   - MIDDLE: `inputs[]` + `outputs.size`
   - SINK: `inputs[]`
3. `chainId`를 체인 설계에 맞게 지정
4. `runtime.execution_phases[].ticks`에 arch별 값을 입력
5. 필요 시 `experiments/native/run_all_tasks.sh`의 `TASK_CONFIGS`에 등록

## 11. 주의 사항

- `SCHED_FIFO` 설정 때문에 일반적으로 root 권한이 필요합니다.
- `TaskHeader + AccumulatedChain` 메타데이터가 `output_size`에 포함되어야 합니다.
- `SINK`(`dasm`)는 내부적으로 최대 32개 chain을 임시 버퍼에 수집합니다.
- 현재 communicator는 `SHM` 구현만 활성화되어 있습니다.

## 12. K3s phase-alignment 실험

### 12.1 실험 질문

Container startup latency 때문에 task의 최초 절대 phase가 deployment마다 달라질
때, task-level phase alignment가 run별 maximum E2E latency를 결정적으로 만드는지
검증한다.

분석 단위는 개별 E2E sample의 분산이 아니다. 각 deployment를 1개 run으로 보고,
측정 구간에서 chain별 maximum data age(MDA)를 하나씩 뽑는다.

```text
deployment run r
  -> e2e_chain_k.csv
  -> MDA[r, k] = max(e2e_latency_us), excluding an unaligned first job

final comparison
  -> distribution of MDA[:, k] across repeated deployments
```

정상적인 기대 결과는 다음과 같다.

- `vanilla`: container startup 차이로 run별 MDA가 달라진다.
- `oci-hook`: container-level 비교군. Task 준비 지연 전에 개입하므로 변동이 남는다.
- `ld-preload`: 제안 방식. 두 번째 job부터 phase가 정렬되어 run별 MDA가 거의 같다.

논문 설정은 모든 Pod가 Running이 된 후 120초 측정하고 configuration별 100회
반복한다. 개발 중에는 작은 `--nums`로 먼저 기능을 확인한 뒤 100회로 확장한다.

### 12.2 실험 구성

| Runner 설정 | Phase system | Hook | 목적 |
|---|---|---|---|
| `--mode vanilla` | off | 없음 | baseline |
| `--mode phase --hook-mode oci-hook` | on | legacy `startContainer` | container-level 비교군 |
| `--mode phase --hook-mode ld-preload` | on | `clock_nanosleep` | 제안 방식 |
| `--mode in-phase` | on, phase=0 | 선택 가능 | injection/정렬 기능 진단 |

`phase` mode는 phase를 즉석에서 계산한다는 뜻이 아니다. 현재 phase 값은
`deployment/k8s/08-phase-daemon-configmap.yaml`에서 읽는다. Kubebuilder
controller 기반 자동 계산 경로는 보존되어 있지만 기본 배포에는 포함되지 않는다.

### 12.3 Local image build와 K3s import

Registry push 대신 Docker에서 ARM64 image를 빌드한 후 하나의 tar로 저장해 K3s
containerd에 import한다.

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
sudo k3s ctr images ls | grep ghcr.io/snu-rtos/rtacc
```

K8s manifest는 import한 local image를 사용할 수 있도록
`imagePullPolicy: IfNotPresent`로 설정되어 있다.

### 12.4 Preflight

```bash
kubectl get nodes
sudo k3s ctr plugins ls | grep nri
test -S /run/nri/nri.sock
cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
```

Timing 측정 시 CPU governor는 `performance`로 고정해야 한다. Task Pod는
`type=task`, `app=<task-name>` label이 있어야 NRI injection 대상이 된다.

### 12.5 반복 실행

Scenario 1은 각 run마다 task/logger Deployment를 새로 생성하므로 container
startup에 따른 phase 변동을 관찰하는 기본 실험이다.

```bash
# 빠른 검증
sudo ./experiments/k8s/run_k8s_experiments.sh \
  --scenario 1 --nums 3 --arch aadp --mode vanilla

sudo ./experiments/k8s/run_k8s_experiments.sh \
  --scenario 1 --nums 3 --arch aadp \
  --mode phase --hook-mode oci-hook

sudo ./experiments/k8s/run_k8s_experiments.sh \
  --scenario 1 --nums 3 --arch aadp \
  --mode phase --hook-mode ld-preload
```

결과는 다음 형태로 저장된다.

```text
experiments/experiment_<timestamp>_<mode>_<hook>_<arch>/
└── scenario1_run_<N>/
    ├── e2e_chain_<id>.csv
    ├── individual_task_<task>.csv
    ├── pod_status.txt
    └── k8s_events.txt
```

현재 반복 runner의 core map은 AADP 전체 9-task 실행을 기준으로 한다. 4-core
Raspberry Pi에서는 그대로 실행하지 말고 Chain 3만 `logger=0`, `sfm=1`,
`planner=2`, `dasm=3`으로 배포하는 별도 profile을 사용해야 한다.

### 12.6 Run별 MDA 비교

세 configuration의 실험 디렉터리를 순서대로 넘긴다.

```bash
python experiments/analysis/chain_comparison_analysis.py \
  experiments/<vanilla> \
  experiments/<legacy-container-hook> \
  experiments/<proposed-ld-preload>
```

출력의 핵심은 chain별 `std_max_ms`와 범위다. 제안 방식은 평균 E2E latency가
항상 같아야 한다는 뜻이 아니라, 반복 deployment에서 관측한 maximum의 분포가
좁아져야 한다. 논문 결과의 기준값은 모든 chain에서 `std_max_ms <= 0.01`이었다.

Phase-system의 상세 구조와 legacy 분류는
[`phase-system/README.md`](phase-system/README.md)를 참고한다.
