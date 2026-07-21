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
