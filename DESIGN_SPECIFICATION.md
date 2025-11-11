# TaskRunner 설계 명세서 (Design Specification)

## 개요

본 문서는 C 기반 실시간 Task Chain 시스템을 C++ 기반으로 재구현한 TaskRunner의 최종 설계 명세를 정의합니다.

**핵심 설계 원칙:**
1. **Functional vs Timing Constraint 분리**: Task YAML은 기능적 제약만, Global .env는 시스템/실험 설정
2. **컨테이너 1:1 매핑**: 단일 범용 binary가 설정 파일에 따라 다른 task로 동작
3. **Fixed Payload Size**: WATERS 2019 Challenge의 data label size 준수
4. **확장 가능한 Chain 추적**: Variable-length chain metadata로 임의 개수의 chain 추적

---

## 1. 데이터 프로토콜

### 1.1 TaskHeader 구조체

```cpp
// 36 bytes - payload 안에 포함됨
struct TaskHeader {
    uint32_t current_task_id;     // 현재 task 식별자
    uint32_t payload_size;         // 전체 payload 크기 (이 구조체 포함)
    uint64_t sequence_number;      // 현재 task의 sequence number
    uint64_t timestamp;            // 현재 task 시작 시간 (microseconds)
    uint32_t num_chains;           // 누적된 chain 개수
    uint32_t reserved1;            // 추후 확장용
    uint32_t reserved2;            // 추후 확장용
} __attribute__((packed));
```

### 1.2 AccumulatedChain 구조체

```cpp
// 16 bytes per chain - payload 안에 포함됨
struct AccumulatedChain {
    uint32_t chain_id;             // Chain 식별자 (1, 3, 4, 5)
    uint32_t reserved;             // 추후 확장용
    uint64_t start_time;           // Chain 시작 시간 (첫 SOURCE의 timestamp)
} __attribute__((packed));
```

### 1.3 Payload 구조

**중요**: TaskHeader와 AccumulatedChain은 **payload 크기 안에 포함**되어야 함

```
┌─────────────────┬──────────────────────────────┬──────────────────┐
│   TaskHeader    │  AccumulatedChain[num_chains] │  Actual Data    │
│   (36 bytes)    │  (16 bytes × N)              │  (M bytes)       │
└─────────────────┴──────────────────────────────┴──────────────────┘
          ← Total = payload_size (e.g., 768000 for detection) →
```

**예시:**

**Detection (SOURCE) - 750KB:**
```
[TaskHeader: 36B][AccumulatedChain: 16B][Detection data: 767948B]
Total: 768000 bytes (750KB)
```

**Planner (SINK) - 2KB, 4 chains:**
```
[TaskHeader: 36B][AccumulatedChain × 4: 64B][Planning data: 1948B]
Total: 2048 bytes (2KB)
```

**실제 Task 데이터 크기 (WATERS 2019 Challenge):**
- LiDAR Grabber → Localization: 1500 KB
- Localization → EKF: 3 KB
- EKF → Planner: 5 KB
- Planner → DASM: 2 KB
- CANbus → Localization: 1 KB
- SFM → Planner: 24 KB
- Lane Detection → Planner: 0.25 KB (256 bytes)
- Detection → Planner: 750 KB

---

## 2. Task 타입 및 동작

### 2.1 Task 타입

- **SOURCE**: 입력 없음, 출력만 (새 chain 시작)
- **MIDDLE**: 입력 + 출력 (chain 정보 전달)
- **SINK**: 입력만, 출력 없음 (E2E logging 수행)

### 2.2 MIDDLE과 SINK의 동작

**핵심**: MIDDLE과 SINK의 처리 로직은 거의 동일

**차이점:**
- SINK: E2E logging 수행, 출력 없음
- MIDDLE: E2E logging 없음, 출력 있음

**공통 로직:**
1. 모든 inputs에서 AccumulatedChain 수집
2. 수집된 모든 chain을 output에 포함
3. 실제 task 데이터 처리

**처리 시나리오:**
- **Inputs 1개 + num_chains N개**: N개의 AccumulatedChain 전달
- **Inputs M개 + 각각 num_chains**: 모든 chain을 합쳐서 전달

### 2.3 SOURCE Task 동작

```cpp
void SourceWorkload::execute() {
    uint8_t* buffer = output_buffer_;
    size_t offset = 0;

    // 1. TaskHeader 작성
    TaskHeader header;
    header.current_task_id = task_id_;
    header.payload_size = config_.output_size;  // e.g., 768000
    header.sequence_number = sequence_++;
    header.timestamp = getCurrentTimeMicros();
    header.num_chains = 1;  // SOURCE는 항상 1개 chain 시작

    memcpy(buffer + offset, &header, sizeof(header));
    offset += sizeof(header);

    // 2. AccumulatedChain 작성
    AccumulatedChain chain;
    chain.chain_id = config_.chainId[0];  // e.g., 5 for detection
    chain.start_time = header.timestamp;   // Chain 시작 시간

    memcpy(buffer + offset, &chain, sizeof(chain));
    offset += sizeof(chain);

    // 3. 실제 데이터 (나머지 공간)
    size_t data_size = config_.output_size - offset;
    generateTaskData(buffer + offset, data_size);

    // 4. 전송
    communicator_->send(buffer, config_.output_size);
}
```

### 2.4 MIDDLE/SINK Task 동작 (통합)

```cpp
void NonSourceWorkload::execute() {
    std::vector<AccumulatedChain> all_chains;

    // 1. 모든 inputs에서 AccumulatedChain 수집
    for (auto& input : inputs_) {
        if (input.has_new_data) {
            TaskHeader* header = (TaskHeader*)input.data;
            AccumulatedChain* chains = (AccumulatedChain*)(input.data + sizeof(TaskHeader));

            // 모든 chain 수집
            for (uint32_t i = 0; i < header->num_chains; i++) {
                all_chains.push_back(chains[i]);
            }
        }
    }

    // 2. Output 구성
    uint8_t* buffer = output_buffer_;
    size_t offset = 0;

    TaskHeader output_header;
    output_header.current_task_id = task_id_;
    output_header.payload_size = config_.output_size;
    output_header.sequence_number = sequence_++;
    output_header.timestamp = getCurrentTimeMicros();
    output_header.num_chains = all_chains.size();  // 수집된 모든 chain

    memcpy(buffer + offset, &output_header, sizeof(output_header));
    offset += sizeof(output_header);

    // 3. 모든 AccumulatedChain 작성
    memcpy(buffer + offset, all_chains.data(),
           sizeof(AccumulatedChain) * all_chains.size());
    offset += sizeof(AccumulatedChain) * all_chains.size();

    // 4. 실제 Task 데이터
    size_t data_size = config_.output_size - offset;
    processTaskData(buffer + offset, data_size);

    // 5. E2E Logging (SINK only)
    if (config_.type == TaskType::SINK) {
        uint64_t completion_time = getCurrentTimeMicros();
        for (auto& chain : all_chains) {
            logger_->logE2E(chain.chain_id,
                           chain.start_time,
                           completion_time);
        }
    }

    // 6. 전송 (MIDDLE only)
    if (config_.type == TaskType::MIDDLE) {
        communicator_->send(buffer, config_.output_size);
    }
}
```

---

## 3. 설정 파일 구조

### 3.1 Task Configuration (YAML)

**파일 위치**: `config/tasks/{task_name}.yaml`

**기본 구조:**

```yaml
task:
  name: "task_name"           # Task 이름
  type: "SOURCE|MIDDLE|SINK"  # Task 타입
  period_ms: 200              # 실행 주기 (ms)
  chainId: [1, 3, 4, 5]       # 속한 chain ID 배열

communication:
  method: "SHM"               # SHM or UDP (현재는 SHM만 구현)

  # SOURCE는 outputs만
  outputs:
    size: 768000              # 출력 데이터 크기 (bytes)

  # MIDDLE/SINK는 inputs 필요
  inputs:
    - source_task: "lidar-grabber"  # 입력 task 이름
      size: 1536000                 # 입력 데이터 크기 (bytes)
    - source_task: "detection"
      size: 768000

runtime:
  execution_phases:
    - name: "preprocessing"
      type: "CPU"             # CPU or GPU
      ticks:
        - arch: "aadp"        # 아키텍처별 ticks
          ticks: 6354526
        - arch: "x86"
          ticks: 8000000
        - arch: "agx-orin"
          ticks: 7200000
        - arch: "rpi4"
          ticks: 12000000

    - name: "gpu_inference"
      type: "GPU"
      ticks:
        - arch: "aadp"
          ticks: 174000000
        - arch: "agx-orin"
          ticks: 200000000
```

**예시 - Detection (SOURCE):**

```yaml
task:
  name: "detection"
  type: "SOURCE"
  period_ms: 200
  chainId: [5]

communication:
  method: "SHM"
  outputs:
    size: 768000

runtime:
  execution_phases:
    - name: "preprocessing"
      type: "CPU"
      ticks:
        - arch: "aadp"
          ticks: 6354526
        - arch: "x86"
          ticks: 8000000
    - name: "gpu_inference"
      type: "GPU"
      ticks:
        - arch: "aadp"
          ticks: 174000000
        - arch: "agx-orin"
          ticks: 200000000
    - name: "postprocessing"
      type: "CPU"
      ticks:
        - arch: "aadp"
          ticks: 1816000
```

**예시 - Localization (MIDDLE):**

```yaml
task:
  name: "localization"
  type: "MIDDLE"
  period_ms: 33
  chainId: [1]

communication:
  method: "SHM"
  inputs:
    - source_task: "lidar-grabber"
      size: 1536000
  outputs:
    size: 512000

runtime:
  execution_phases:
    - name: "localization"
      type: "CPU"
      ticks:
        - arch: "aadp"
          ticks: 100000000
        - arch: "x86"
          ticks: 120000000
```

**예시 - Planner (SINK):**

```yaml
task:
  name: "planner"
  type: "SINK"
  period_ms: 15
  chainId: [1, 3, 4, 5]

communication:
  method: "SHM"
  inputs:
    - source_task: "ekf"
      size: 5120
    - source_task: "sfm"
      size: 24576
    - source_task: "lane"
      size: 32768
    - source_task: "detection"
      size: 768000
  # outputs 없음 (SINK)

runtime:
  execution_phases:
    - name: "planning"
      type: "CPU"
      ticks:
        - arch: "aadp"
          ticks: 24873529
        - arch: "x86"
          ticks: 30000000
```

**예시 - Planner (MIDDLE로 전환 시):**

```yaml
task:
  name: "planner"
  type: "MIDDLE"
  period_ms: 15
  chainId: [1, 3, 4, 5]

communication:
  method: "SHM"
  inputs:
    - source_task: "ekf"
      size: 5120
    - source_task: "detection"
      size: 768000
  outputs:
    size: 2048  # MIDDLE이므로 outputs 필요

runtime:
  execution_phases:
    - name: "planning"
      type: "CPU"
      ticks:
        - arch: "aadp"
          ticks: 24873529
```

### 3.2 Hardware Specification (YAML)

**파일 위치**: `config/hardware.yaml`

```yaml
architectures:
  aadp:
    cpu_frequency_hz: 2800000000
    gpu_frequency_hz: 1000000000
    avg_cycles_per_loop: 16

  agx-orin:
    cpu_frequency_hz: 2200000000
    gpu_frequency_hz: 1300000000
    avg_cycles_per_loop: 14

  x86:
    cpu_frequency_hz: 3500000000
    gpu_frequency_hz: 0  # No GPU
    avg_cycles_per_loop: 18

  rpi4:
    cpu_frequency_hz: 1500000000
    gpu_frequency_hz: 500000000
    avg_cycles_per_loop: 20
```

### 3.3 Global Configuration (.env)

**파일 위치**: `.env` (binary 실행 시) 또는 K8s ConfigMap

**Global 설정 (모든 task 동일):**

```bash
# Architecture
ARCH=aadp

# Logging
LOGGER_IP=127.0.0.1
LOGGER_PORT=9999

# Scheduling
SCHED_TYPE=fifo           # fifo or deadline
SCHED_RUNTIME_RATIO=0.8   # deadline일 때만 사용 (default: 0.8)

# Real-time
HYPER_PERIOD_MS=6600

# Shared Memory
SHARED_MEMORY_BASE_PATH=/dev/shm/rtacc
```

**Task-specific 설정 (각 task별로 다름):**

```bash
# Phase offset (default: 0.0)
OFFSET_FOR_PHASE_MS=100.5
```

---

## 4. Shared Memory 구조

### 4.1 경로 규칙

**Base Path**: `SHARED_MEMORY_BASE_PATH` 환경변수로 설정 (default: `/dev/shm/rtacc`)

**Task별 경로**: `{SHARED_MEMORY_BASE_PATH}/{task_name}/data`

**예시:**
```bash
/dev/shm/rtacc/detection/data
/dev/shm/rtacc/localization/data
/dev/shm/rtacc/planner/data
```

**장점:**
- 보안: 각 task의 데이터가 별도 디렉토리에 격리
- K8s 배포: 각 task별 볼륨 마운트 용이
- 디버깅: Task별 데이터 확인 편리

### 4.2 Double Buffering

기존 C 시스템과 동일한 lock-free double buffering 사용:

```cpp
typedef struct {
    atomic_int current_idx;   // 0 = buffer_A, 1 = buffer_B
    size_t buffer_size;       // 각 버퍼 크기
    char data[];              // [buffer_A][buffer_B]
} shared_memory_buffer_t;
```

---

## 5. 스케줄링

### 5.1 SCHED_FIFO

**설정:**
```bash
SCHED_TYPE=fifo
```

**구현:**
- Real-time priority 99
- CPU affinity (optional, K8s manifest에서 설정)
- Hyper-period 동기화 (6600ms 경계 정렬)
- Phase offset (OFFSET_FOR_PHASE_MS)

### 5.2 SCHED_DEADLINE

**설정:**
```bash
SCHED_TYPE=deadline
SCHED_RUNTIME_RATIO=0.8
```

**파라미터 계산:**
```cpp
// Task period_ms = 200
sched_attr.sched_period = 200 * 1e6;              // 200ms (nanoseconds)
sched_attr.sched_deadline = 200 * 1e6;            // = period
sched_attr.sched_runtime = 200 * 1e6 * 0.8;       // 160ms (ratio 적용)
```

---

## 6. 실행 시뮬레이션

### 6.1 CPU Workload (Busy Loop)

```cpp
void delay_cycles(uint64_t ticks) {
    uint64_t loops = ticks / avg_cycles_per_loop;
    static volatile uint64_t sink;
    uint64_t acc = 1;

    for (uint64_t i = 0; i < loops; i++) {
        acc = standard_code(acc);  // Assembly serialization
    }

    sink = acc;  // DCE prevention
}
```

**필요 정보:**
- `ticks`: Task YAML의 arch별 ticks
- `avg_cycles_per_loop`: hardware.yaml의 arch별 값

### 6.2 GPU Workload (Sleep Simulation)

```cpp
void delay_gpu(uint64_t gpu_ticks, uint64_t gpu_frequency_hz) {
    double duration_sec = (double)gpu_ticks / gpu_frequency_hz;
    uint64_t duration_ns = duration_sec * 1e9;

    struct timespec ts = {
        .tv_sec = duration_ns / 1000000000ULL,
        .tv_nsec = duration_ns % 1000000000ULL
    };

    clock_nanosleep(CLOCK_MONOTONIC, 0, &ts, NULL);
}
```

**필요 정보:**
- `gpu_ticks`: Task YAML의 arch별 ticks
- `gpu_frequency_hz`: hardware.yaml의 arch별 GPU frequency

---

## 7. 로깅

### 7.1 로깅 타입

1. **Individual Task Logging**: 모든 task (SOURCE, MIDDLE, SINK)
   - Task 이름, sequence, arrival_time, completion_time, response_time
   - 파일: `logs/individual_response_chain_{chain_id}.txt`

2. **Middle Task Logging**: MIDDLE task만
   - 이전 task의 정보, partial response_time
   - 파일: `logs/middle_response_chain_{chain_id}.txt`

3. **E2E Logging**: SINK task만
   - Chain ID, start_time, completion_time, E2E latency
   - 파일: `logs/e2e_response_chain_{chain_id}.txt`

### 7.2 비동기 UDP 로깅

**아키텍처:**
```
Task Container (Client) --UDP--> Logger Container (Server)
                        Port 9999
```

**LogMessage 프로토콜**: 256 bytes (UDP fragmentation 방지)

**Fallback**: UDP 실패 시 파일 로깅

---

## 8. 배포 모델

### 8.1 Native Binary

**실행:**
```bash
# 환경변수 로드
export ARCH=aadp
export LOGGER_IP=127.0.0.1
export OFFSET_FOR_PHASE_MS=0.0

# Task 실행
./build/task-runner --config config/tasks/detection.yaml
```

### 8.2 Docker Container

**docker-compose.yml:**
```yaml
services:
  detection:
    image: task-runner:latest
    environment:
      - ARCH=aadp
      - LOGGER_IP=logger
      - OFFSET_FOR_PHASE_MS=100.5
    volumes:
      - ./config/tasks/detection.yaml:/app/config/task.yaml:ro
      - ./config/hardware.yaml:/app/config/hardware.yaml:ro
      - /dev/shm:/dev/shm
```

### 8.3 Kubernetes

**ConfigMap:**
```yaml
apiVersion: v1
kind: ConfigMap
metadata:
  name: global-config
data:
  ARCH: "aadp"
  LOGGER_IP: "logger-service"
  HYPER_PERIOD_MS: "6600"
  SHARED_MEMORY_BASE_PATH: "/dev/shm/rtacc"
```

**Deployment:**
```yaml
apiVersion: apps/v1
kind: Deployment
metadata:
  name: detection-task
spec:
  template:
    spec:
      containers:
      - name: task-runner
        image: task-runner:latest
        envFrom:
        - configMapRef:
            name: global-config
        env:
        - name: OFFSET_FOR_PHASE_MS
          value: "100.5"
        volumeMounts:
        - name: task-config
          mountPath: /app/config/task.yaml
          subPath: detection.yaml
```

---

## 9. Logger Binary

**별도 실행 파일**: `logger` (task-runner와 독립)

**실행:**
```bash
# 환경변수에서만 설정 읽기
LOGGER_IP=0.0.0.0 LOGGER_PORT=9999 ./build/logger
```

**기능:**
- UDP 포트 9999에서 LogMessage 수신
- 300ms 주기로 파일 batch write
- 3가지 로깅 타입 처리

**설정 파일 없음**: 코드에 하드코딩

---

## 10. 시나리오 예시

### Chain 1: LiDAR → Localization → EKF → Planner

**LiDAR (SOURCE):**
```
Output (1536000 bytes):
[TaskHeader: num_chains=1, timestamp=1000]
[AccumulatedChain: chain_id=1, start_time=1000]
[LiDAR data: 1535948 bytes]
```

**Localization (MIDDLE):**
```
Input: num_chains=1, chains=[(1, 1000)]
Output (512000 bytes):
[TaskHeader: num_chains=1, timestamp=1020]
[AccumulatedChain: chain_id=1, start_time=1000]  ← 그대로 전달
[Localization data: 511948 bytes]
```

**EKF (MIDDLE):**
```
Input: num_chains=1, chains=[(1, 1000)]
Output (5120 bytes):
[TaskHeader: num_chains=1, timestamp=1040]
[AccumulatedChain: chain_id=1, start_time=1000]  ← 그대로 전달
[EKF data: 5068 bytes]
```

**Planner (SINK):**
```
Inputs:
  - EKF:       chains=[(1, 1000)]
  - Detection: chains=[(5, 1500)]
  - SFM:       chains=[(3, 1200)]
  - Lane:      chains=[(4, 1300)]

Collected: [(1, 1000), (5, 1500), (3, 1200), (4, 1300)]

E2E Logging:
  - Chain 1: latency = 1055 - 1000 = 55us
  - Chain 5: latency = 1055 - 1500 = -445us (not ready)
  - Chain 3: latency = 1055 - 1200 = -145us
  - Chain 4: latency = 1055 - 1300 = -245us

(SINK이므로 전송 없음)
```

### Planner가 MIDDLE이 되는 경우

**Planner (MIDDLE):**
```
Inputs:
  - EKF:       chains=[(1, 1000)]
  - Detection: chains=[(5, 1500)]

Output (2048 bytes):
[TaskHeader: num_chains=2, timestamp=1055]
[AccumulatedChain: chain_id=1, start_time=1000]
[AccumulatedChain: chain_id=5, start_time=1500]
[Planning data: 1960 bytes]

전송 to downstream task
```

---

## 11. 구현 체크리스트

### Phase 1: 핵심 프레임워크
- [ ] TaskHeader, AccumulatedChain 구조체 구현
- [ ] TaskConfig YAML 파서
- [ ] Hardware spec YAML 파서
- [ ] 환경변수 로더
- [ ] TaskFactory 구현
- [ ] 주요 인터페이스 구현

### Phase 2: Workload 구현
- [ ] SourceWorkload 구현
- [ ] MiddleWorkload/SinkWorkload 통합 구현
- [ ] Execution phase 시뮬레이션 (CPU/GPU)
- [ ] AccumulatedChain 수집 및 전달 로직

### Phase 3: 통신 및 스케줄링
- [ ] Shared Memory 통신 (double buffering)
- [ ] FIFO Scheduler 구현
- [ ] SCHED_DEADLINE Scheduler 구현
- [ ] Hyper-period 동기화

### Phase 4: 로깅 및 배포
- [ ] Async UDP Logger 구현
- [ ] Logger binary 구현
- [ ] Docker 이미지 빌드
- [ ] K8s manifest 작성

### Phase 5: 테스트 및 검증
- [ ] Chain 1 시나리오 테스트
- [ ] Planner MIDDLE 전환 테스트
- [ ] 성능 벤치마크
- [ ] 기존 C 시스템과 호환성 검증

---

## 12. 참고 사항

### 기존 C 시스템 호환성

- **데이터 프로토콜**: TaskHeader 크기 및 필드 순서 호환 (num_chains 추가)
- **Shared Memory**: 동일한 double buffering 메커니즘
- **로깅 형식**: 파일 구조 및 포맷 동일
- **Timing**: Hyper-period, phase offset 동일

### 확장 계획

- [ ] CUDA 기반 GPU busy loop
- [ ] 동적 task 추가/제거
- [ ] Runtime configuration reload
- [ ] Advanced E2E metrics (data age, reaction time)

---

## 13. Phase Daemon Integration (v6.0)

### 13.1 개요

Phase Controller로부터 계산된 최적 phase offset을 UDS(Unix Domain Socket)를 통해 동적으로 수신하여 정확한 첫 activation 시점을 결정합니다. 이를 통해 K8s 환경에서도 hyperperiod 기반 phase 동기화를 구현할 수 있습니다.

### 13.2 아키텍처

```
┌─────────────────────┐
│  Phase Controller   │ (Kubebuilder CRD + Controller)
│  (별도 프로세스)     │
│                     │
│ - CRD 파싱          │
│ - DAG 구성          │
│ - Phase 계산        │
│ - ConfigMap 업데이트 │
└──────────┬──────────┘
           │
    ┌──────┴──────┐
    │ ConfigMap   │ (phase 오프셋 저장)
    │             │
    │ task_name → │
    │ phase_us    │
    └──────┬──────┘
           │
    ┌──────v──────────────┐
    │ Phase Daemon        │ (DaemonSet, 각 노드)
    │                     │
    │ - ConfigMap 감시    │
    │ - Phase offset 로드 │
    │ - UDS 요청 응답     │
    └──────┬──────────────┘
           │
      UDS Port 9999
    /dev/shm/phase-daemon.sock
           │
    ┌──────v──────────────┐
    │ Task Pod            │
    │ (Detection, etc)    │
    │                     │
    │ FIFOScheduler       │
    │ - Daemon 쿼리       │
    │ - T0 계산           │
    │ - Activation 동기화 │
    └─────────────────────┘
```

### 13.3 Protocol (UDS)

#### Request (32 bytes)

```cpp
#pragma pack(push, 1)
struct PhaseDaemonRequest {
    char task_name[32];  // Task 이름 (null-terminated)
};
#pragma pack(pop)
```

#### Response (24 bytes)

```cpp
#pragma pack(push, 1)
struct PhaseDaemonResponse {
    uint64_t tv_sec;    // 절대 시간 (seconds)
    uint64_t tv_nsec;   // 절대 시간 (nanoseconds, 0-999999999)
    int32_t status;     // 0=success, -1=error
    uint32_t reserved;  // alignment padding
};
#pragma pack(pop)
```

### 13.4 Phase 계산 (Daemon Side)

#### 계산식

```
1. 다음 hyperperiod 경계:
   base_time_us = (⌊now_us / hyperperiod_us⌋ + 1) × hyperperiod_us

2. Phase offset 추가:
   candidate_time_us = base_time_us + phase_offset_us

3. 더 빠른 시작 시점 (현재 이후 가장 가까운 주기):
   k = ⌈(candidate_time_us - now_us) / period_us⌉
   next_activation_us = candidate_time_us - k × period_us

4. us → sec/nsec 분리:
   tv_sec = next_activation_us / 1,000,000
   tv_nsec = (next_activation_us % 1,000,000) × 1,000
```

#### 계산 예시

```
현재 상황:
- now = 1,500,000 us
- hyperperiod = 6,600,000 us
- period = 200,000 us
- phase_offset = 42,000 us

Step 1: 다음 hyperperiod 경계
base_time = (⌊1,500,000 / 6,600,000⌋ + 1) × 6,600,000 = 6,600,000 us

Step 2: Phase offset 추가
candidate = 6,600,000 + 42,000 = 6,642,000 us

Step 3: 더 빠른 시작 시점
k = ⌈(6,642,000 - 1,500,000) / 200,000⌉ = 26
next_activation = 6,642,000 - 26 × 200,000 = 1,442,000 us

Step 4: sec/nsec 분리
tv_sec = 1,442,000 / 1,000,000 = 1
tv_nsec = 442,000 × 1,000 = 442,000,000
```

### 13.5 FIFOScheduler 수정

#### FIFOScheduler.h (Private 메서드 추가)

```cpp
private:
    /**
     * @brief Query phase daemon for next activation time
     * @param task_name Task name to query
     * @param out_tv_sec Output: seconds
     * @param out_tv_nsec Output: nanoseconds
     * @return true if query successful, false otherwise
     */
    bool queryPhaseDaemon(const char* task_name,
                         uint64_t* out_tv_sec,
                         uint64_t* out_tv_nsec);
```

#### FIFOScheduler.cpp (구현)

**Protocol 구조체**:
```cpp
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <thread>
#include <chrono>

#pragma pack(push, 1)
struct PhaseDaemonRequest {
    char task_name[32];
};

struct PhaseDaemonResponse {
    uint64_t tv_sec;
    uint64_t tv_nsec;
    int32_t status;
    uint32_t reserved;
};
#pragma pack(pop)
```

**queryPhaseDaemon() 메서드**:
1. Socket 생성 (AF_UNIX, SOCK_STREAM)
2. Daemon 연결 (3회 retry, 100ms 간격)
3. Request 전송 (task_name)
4. Response 수신 (sec, nsec, status)
5. 결과 검증 후 반환

**waitNextCycle() 수정**:
1. `USE_PHASE_DAEMON` 환경변수 확인
2. Daemon 쿼리 시도 (`TASK_NAME` 사용)
3. 성공: Response의 sec/nsec 직접 timespec에 대입
4. 실패: ERROR_LOG 출력 후 false 반환 (프로세스 종료)
5. Daemon 미사용: `OFFSET_FOR_PHASE_MS` 환경변수로 fallback

### 13.6 환경변수

#### Global 설정 (ConfigMap)

```yaml
apiVersion: v1
kind: ConfigMap
metadata:
  name: global-config
  namespace: default
data:
  ARCH: "aadp"
  LOGGER_IP: "logger-service"
  HYPER_PERIOD_MS: "6600"
  USE_PHASE_DAEMON: "1"
  PHASE_DAEMON_SOCKET: "/dev/shm/phase-daemon.sock"
  OFFSET_FOR_PHASE_MS: "0.0"
```

#### Task-specific 설정 (Pod)

```yaml
env:
- name: TASK_NAME
  valueFrom:
    fieldRef:
      fieldPath: metadata.labels['app']
```

#### 로컬 실행

**Phase Daemon 사용**:
```bash
USE_PHASE_DAEMON=1 TASK_NAME=detection PHASE_DAEMON_SOCKET=/dev/shm/phase-daemon.sock \
  ./build/task-runner config/tasks/detection.yaml
```

**Phase Daemon 미사용**:
```bash
OFFSET_FOR_PHASE_MS=100.5 ./build/task-runner config/tasks/detection.yaml
```

### 13.7 단위 통일

| 항목 | 단위 |
|------|------|
| Task period | ms |
| Phase offset | us |
| Absolute time (tv_sec) | seconds |
| Absolute time (tv_nsec) | nanoseconds |
| Hyperperiod | ms |

### 13.8 에러 처리

| 상황 | 처리 | 로깅 |
|------|------|------|
| Daemon 연결 실패 (3회) | 프로세스 종료 | ERROR |
| Daemon 에러 응답 | 프로세스 종료 | ERROR |
| USE_PHASE_DAEMON=0 | 환경변수 offset | DEBUG |

### 13.9 Retry 로직

- 3회 재시도
- 100ms 간격
- 목적: DaemonSet 초기화 지연 대응

### 13.10 파일 변경 범위

| 파일 | 변경 내용 |
|------|----------|
| `src/schedulers/FIFOScheduler.h` | `queryPhaseDaemon()` 선언 |
| `src/schedulers/FIFOScheduler.cpp` | 구현 + 수정 |

---

**문서 버전**: 1.1
**최종 수정일**: 2025-11-12
**상태**: Phase Daemon Integration 설계 완료, 구현 대기
