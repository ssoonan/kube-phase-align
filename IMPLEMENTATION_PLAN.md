# TaskRunner 구현 계획 (Implementation Plan)

## 1. 개요

본 문서는 **DESIGN_SPECIFICATION.md**를 바탕으로 실제 구현 시 참고할 세부 계획을 정의합니다.

**기본 방침:**
- **Option A 채택**: 기존 C++ 헤더 수정 및 활용
- **C++ 기능 적극 활용**: 스마트 포인터, RAII, STL 컨테이너
- **기존 C 구현 참고**: Shared Memory 구현은 `../src/common.c` 기반
- **단계적 구현**: Phase별로 빌드 가능한 단위로 진행

---

## 2. 기존 코드 재사용 전략

### ✅ 그대로 사용 가능 (수정 최소)

#### 2.1 Utils.h/cpp
**위치**: `src/core/Utils.h`

**재사용 함수:**
```cpp
// 실시간 유틸리티
void delay_cycles(uint64_t cycles);              // ✅ 그대로 사용
bool setCpuAffinity(int cpu_core);               // ✅ 그대로 사용
bool setSchedulingPolicy(int policy, int priority); // ✅ 그대로 사용
bool setDeadlineScheduling(...);                 // ✅ 그대로 사용

// 시간 유틸리티
uint64_t timespecToMicroseconds(...);            // ✅ 그대로 사용
uint64_t alignToHyperPeriod(...);                // ✅ 그대로 사용

// 환경변수 로더
std::string getEnvironmentVariable(...);         // ✅ 그대로 사용
double getEnvironmentVariableAsDouble(...);      // ✅ 그대로 사용
int getEnvironmentVariableAsInt(...);            // ✅ 그대로 사용
```

**추가 필요:**
```cpp
// Hardware spec 로더
struct HardwareSpec {
    uint64_t cpu_frequency_hz;
    uint64_t gpu_frequency_hz;
    int avg_cycles_per_loop;
};

HardwareSpec loadHardwareSpec(const std::string& arch);
```

#### 2.2 IScheduler.h
**위치**: `src/interfaces/IScheduler.h`

**변경 사항**: 없음, 그대로 사용 ✅

#### 2.3 IWorkload.h, ICommunicator.h, ILogger.h
**위치**: `src/interfaces/`

**변경 사항**: 최소 수정 (TaskType enum 확인 필요)

---

### 🔧 수정 필요

#### 2.4 TaskHeader.h - 완전 재작성
**위치**: `src/core/TaskHeader.h`

**변경 사항:**

**OLD (기존):**
```cpp
struct TaskHeader {
    uint32_t current_task_id;
    uint32_t chain_id;              // ❌ 단일 chain
    uint64_t sequence_number;
    uint64_t timestamp;
    uint32_t payload_size;
    uint32_t cumulative_data_size;  // ❌ CumulativeChainData
    uint32_t chain_type;
    uint32_t reserved;
} __attribute__((packed));

struct CumulativeChainData {
    uint32_t num_tasks;
    uint32_t reserved;
    TaskInfo tasks[];               // ❌ 복잡한 TaskInfo 배열
} __attribute__((packed));
```

**NEW (새 설계):**
```cpp
struct TaskHeader {
    uint32_t current_task_id;
    uint32_t payload_size;          // ✅ 전체 payload 크기
    uint64_t sequence_number;
    uint64_t timestamp;
    uint32_t num_chains;            // ✅ 누적된 chain 개수
    uint32_t reserved1;
    uint32_t reserved2;
} __attribute__((packed));          // 36 bytes

struct AccumulatedChain {
    uint32_t chain_id;
    uint32_t reserved;
    uint64_t start_time;            // ✅ Chain 시작 시간만
} __attribute__((packed));          // 16 bytes
```

**헬퍼 클래스:**
```cpp
class TaskDataBuffer {
private:
    std::vector<uint8_t> buffer_;

public:
    // 초기화
    bool initialize(size_t total_size);

    // Header 접근
    TaskHeader* getHeader();
    const TaskHeader* getHeader() const;

    // AccumulatedChain 배열 접근
    AccumulatedChain* getChains();
    const AccumulatedChain* getChains() const;

    // Payload 접근
    void* getPayload();
    const void* getPayload() const;
    size_t getPayloadSize() const;

    // 전체 버퍼
    uint8_t* data() { return buffer_.data(); }
    const uint8_t* data() const { return buffer_.data(); }
    size_t size() const { return buffer_.size(); }

    // 파싱
    bool parseFromRawBuffer(const uint8_t* data, size_t size);
};
```

#### 2.5 TaskConfig.h - 부분 수정
**위치**: `src/core/TaskConfig.h`

**변경 사항:**

**ExecutionPhase 수정:**
```cpp
// OLD
struct ExecutionPhase {
    std::string name;
    uint64_t ticks;                    // ❌ 단일 arch
    std::string type;
};

// NEW
struct ArchTicks {
    std::string arch;                  // "aadp", "x86", "agx-orin", "rpi4"
    uint64_t ticks;
};

struct ExecutionPhase {
    std::string name;                  // "preprocessing", "gpu_inference"
    std::string type;                  // "CPU", "GPU"
    std::vector<ArchTicks> ticks;      // ✅ arch별 ticks 배열
};
```

**CommEndpoint 수정:**
```cpp
// OLD
struct CommEndpoint {
    std::string target;
    std::string service;               // ❌ UDP 서비스 주소
    size_t payload_size;
    CommunicationProtocol protocol;
    int chain_id;
};

// NEW
struct CommEndpoint {
    std::string source_task;           // ✅ 입력 task 이름
    size_t size;                       // ✅ 데이터 크기
    int chain_id;                      // ✅ chain ID (선택적)
};

struct CommunicationConfig {
    std::string method;                // "SHM" (현재는 SHM만)
    std::vector<CommEndpoint> inputs;  // MIDDLE/SINK용
    CommEndpoint output;               // SOURCE/MIDDLE용 (단일 출력)
};
```

**GlobalConfig 제거:**
- `.env` 환경변수로 대체
- `hardware.yaml`로 분리

---

## 3. Shared Memory 통신 구현

### 3.1 기존 C 구현 분석

**참고 파일**: `../src/common.c` (lines 1393-1689)

**핵심 구조:**
```c
// Double Buffer 구조체
typedef struct {
    atomic_int current_idx;   // 0 or 1
    size_t buffer_size;       // 각 버퍼 크기
    char data[];              // [buffer_A][buffer_B]
} shared_memory_buffer_t;

// Producer
typedef struct {
    char shm_path[256];              // /dev/shm/waters2019/{task_name}
    int fd;
    void *mapped_addr;
    size_t total_size;
    shared_memory_buffer_t *shm_buf;
    bool is_initialized;
} shm_producer_t;

// Consumer
typedef struct {
    char shm_paths[16][256];
    int fds[16];
    void *mapped_addrs[16];
    shared_memory_buffer_t *shm_bufs[16];
    int input_count;
    bool is_initialized;
} shm_consumer_t;
```

**주요 함수:**
```c
// Producer
int shm_producer_init(shm_producer_t *producer, const char *task_name, size_t buffer_size);
int shm_producer_write(shm_producer_t *producer, const void *data, size_t size);
void shm_producer_cleanup(shm_producer_t *producer);

// Consumer
int shm_consumer_init(shm_consumer_t *consumer, task_input_config_t *inputs, int input_count);
uint8_t *shm_consumer_get_input_data(shm_consumer_t *consumer, int input_index);
bool shm_consumer_has_new_input_data(shm_consumer_t *consumer, int input_index);
void shm_consumer_cleanup(shm_consumer_t *consumer);
```

### 3.2 C++ 래퍼 클래스 설계

**위치**: `src/communicators/SHMCommunicator.h`

```cpp
#pragma once

#include "interfaces/ICommunicator.h"
#include <string>
#include <vector>
#include <memory>
#include <atomic>

/**
 * @brief Shared Memory 통신 구현 (Double Buffering)
 *
 * 기존 C 구현(../src/common.c)을 C++ 클래스로 래핑
 */
class SHMCommunicator : public ICommunicator {
private:
    struct SHMBuffer {
        std::atomic<int> current_idx;  // 0 or 1
        size_t buffer_size;
        char data[];                   // Flexible array
    };

    // Producer state
    struct ProducerState {
        std::string shm_path;          // /dev/shm/waters2019/{task_name}/data
        int fd = -1;
        void* mapped_addr = nullptr;
        size_t total_size = 0;
        SHMBuffer* shm_buf = nullptr;
        bool initialized = false;
    };

    // Consumer state
    struct ConsumerState {
        struct Input {
            std::string shm_path;
            int fd = -1;
            void* mapped_addr = nullptr;
            SHMBuffer* shm_buf = nullptr;
        };
        std::vector<Input> inputs;
        bool initialized = false;
    };

    std::unique_ptr<ProducerState> producer_;
    std::unique_ptr<ConsumerState> consumer_;

    std::string task_name_;
    std::string shm_base_path_;        // default: /dev/shm/waters2019

public:
    SHMCommunicator();
    ~SHMCommunicator();

    // ICommunicator interface
    bool initialize(const CommunicationConfig& config) override;
    bool send(const std::string& target, const void* data, size_t size) override;
    bool receive(const std::string& source, void* buffer, size_t& size) override;
    bool poll(const std::string& source, int timeout_ms = 0) override;
    void shutdown() override;

    /**
     * @brief Get input data pointer (zero-copy)
     * @param input_index Input index
     * @return Data pointer to current buffer
     */
    const uint8_t* getInputData(int input_index);

private:
    // Producer methods (C 함수 래핑)
    bool initProducer(const std::string& task_name, size_t buffer_size);
    bool writeProducer(const void* data, size_t size);
    void cleanupProducer();

    // Consumer methods (C 함수 래핑)
    bool initConsumer(const std::vector<CommEndpoint>& inputs);
    const uint8_t* getConsumerData(int input_index);
    void cleanupConsumer();

    // Helper methods
    std::string buildSHMPath(const std::string& task_name);
    int ensureSHMFileExists(const std::string& path, size_t size, int flags);
};
```

**구현 전략:**
1. 기존 C 함수 로직을 C++ 메서드로 이식
2. RAII 패턴으로 자동 cleanup
3. `std::atomic<int>`로 lock-free 보장

---

## 4. Task 데이터 크기 매핑

**참고**: WATERS 2019 Challenge 명세

```cpp
// config/task_sizes.h (또는 TaskConfig에 포함)
namespace TaskSizes {
    constexpr size_t LIDAR_OUTPUT = 1500 * 1024;      // 1500 KB
    constexpr size_t LOCALIZATION_OUTPUT = 3 * 1024;  // 3 KB
    constexpr size_t EKF_OUTPUT = 5 * 1024;           // 5 KB
    constexpr size_t PLANNER_OUTPUT = 2 * 1024;       // 2 KB
    constexpr size_t CANBUS_OUTPUT = 1 * 1024;        // 1 KB
    constexpr size_t SFM_OUTPUT = 24 * 1024;          // 24 KB
    constexpr size_t LANE_OUTPUT = 256;               // 256 B
    constexpr size_t DETECTION_OUTPUT = 750 * 1024;   // 750 KB
}
```

**YAML 설정 예시:**
```yaml
# detection.yaml
communication:
  method: "SHM"
  outputs:
    size: 768000  # 750KB + 여유 (TaskHeader + AccumulatedChain 포함)
```

---

## 5. 구현 우선순위 및 순서

### Phase 1: 핵심 데이터 구조 (1-2일)
**목표**: 컴파일 가능한 기본 구조 완성

1. **TaskHeader.h 재작성** ✅
   - `TaskHeader` 구조체 (36 bytes)
   - `AccumulatedChain` 구조체 (16 bytes)
   - `TaskDataBuffer` 헬퍼 클래스

2. **TaskConfig.h 수정** ✅
   - `ArchTicks` 구조체 추가
   - `ExecutionPhase` 수정
   - `CommunicationConfig` SHM 대응

3. **Utils.h/cpp 확장** ✅
   - `HardwareSpec loadHardwareSpec(arch)` 추가
   - `hardware.yaml` 파서 추가

### Phase 2: Shared Memory 통신 (1-2일)
**목표**: 기본 send/receive 동작 확인

1. **SHMCommunicator.h/cpp 구현** ✅
   - 기존 C 코드 이식
   - Producer/Consumer 초기화
   - Double buffering write/read

2. **단위 테스트** ✅
   - Producer → Consumer 데이터 전송
   - Multiple consumers 테스트

### Phase 3: Workload 구현 (2-3일)
**목표**: SOURCE/MIDDLE/SINK 동작 검증

1. **SourceWorkload.cpp** ✅
   - `execute()`: delay_cycles → create TaskHeader → SHM write
   - AccumulatedChain 1개 생성
   - Individual logging

2. **MiddleWorkload.cpp** ✅
   - `execute()`: SHM read → parse chains → append → SHM write
   - AccumulatedChain 수집 및 전달
   - Middle logging

3. **SinkWorkload.cpp** ✅
   - `execute()`: SHM read → collect all chains → E2E logging
   - E2E latency 계산

### Phase 4: 스케줄링 및 메인 엔진 (2일)
**목표**: 전체 시스템 통합

1. **FIFOScheduler.cpp** ✅
   - Hyper-period 동기화
   - Phase offset 지원

2. **TaskRunner.cpp** ✅
   - Task 초기화
   - 메인 실행 루프
   - Signal handling

3. **TaskFactory.cpp** ✅
   - Plugin 등록
   - 컴포넌트 생성

### Phase 5: 설정 파일 및 로깅 (1-2일)
**목표**: 완전한 설정 기반 실행

1. **Task YAML 파일** ✅
   - detection.yaml
   - localization.yaml
   - ekf.yaml
   - planner.yaml

2. **hardware.yaml** ✅
   - aadp, agx-orin, x86, rpi4

3. **AsyncLogger** ✅
   - UDP 로깅 (기존 구현 재사용 가능)

### Phase 6: 테스트 및 검증 (2-3일)
**목표**: Chain 1 완전 동작

1. **Detection 단독 실행** ✅
2. **Chain 1 통합 테스트** ✅
3. **성능 벤치마크** ✅

---

## 6. 디렉토리 구조 (최종)

```
task-runner/
├── CMakeLists.txt
├── build.sh
├── DESIGN_SPECIFICATION.md      # 설계 명세
├── IMPLEMENTATION_PLAN.md        # 본 문서
├── src/
│   ├── main.cpp
│   ├── interfaces/               # ✅ 그대로 사용
│   │   ├── IScheduler.h
│   │   ├── IWorkload.h
│   │   ├── ICommunicator.h
│   │   └── ILogger.h
│   ├── core/
│   │   ├── TaskHeader.h         # 🔧 완전 재작성
│   │   ├── TaskHeader.cpp       # 🆕 구현 필요
│   │   ├── TaskConfig.h         # 🔧 부분 수정
│   │   ├── TaskConfig.cpp       # 🆕 구현 필요
│   │   ├── TaskRunner.h         # ✅ 그대로 사용
│   │   ├── TaskRunner.cpp       # 🆕 구현 필요
│   │   ├── TaskFactory.h        # ✅ 그대로 사용
│   │   ├── TaskFactory.cpp      # 🆕 구현 필요
│   │   ├── Utils.h              # ✅ 거의 그대로 사용
│   │   └── Utils.cpp            # 🆕 구현 필요
│   ├── schedulers/
│   │   ├── FIFOScheduler.h      # ✅ 그대로 사용
│   │   └── FIFOScheduler.cpp    # 🆕 구현 필요
│   ├── workloads/
│   │   ├── SourceWorkload.h     # 🔧 로직 수정
│   │   ├── SourceWorkload.cpp   # 🆕 새 프로토콜로 구현
│   │   ├── MiddleWorkload.h     # 🔧 로직 수정
│   │   ├── MiddleWorkload.cpp   # 🆕 새 프로토콜로 구현
│   │   ├── SinkWorkload.h       # 🔧 로직 수정
│   │   └── SinkWorkload.cpp     # 🆕 새 프로토콜로 구현
│   ├── communicators/
│   │   ├── SHMCommunicator.h    # 🆕 새로 작성 (C 코드 이식)
│   │   └── SHMCommunicator.cpp  # 🆕 구현 필요
│   └── loggers/
│       ├── AsyncLogger.h        # ✅ 그대로 사용 가능
│       └── AsyncLogger.cpp      # 🆕 구현 필요
├── config/
│   ├── hardware.yaml            # 🆕 새로 작성
│   └── tasks/
│       ├── detection.yaml       # 🆕 새로 작성
│       ├── lidar-grabber.yaml
│       ├── localization.yaml
│       ├── ekf.yaml
│       ├── sfm.yaml
│       ├── lane.yaml
│       └── planner.yaml
└── .env.example                 # 🆕 템플릿 작성
```

---

## 7. 핵심 구현 포인트

### 7.1 TaskHeader 파싱 및 생성

**SOURCE Task (detection):**
```cpp
void SourceWorkload::execute() {
    // 1. Arrival time 계산
    uint64_t arrival_time_us = calculateArrivalTime();

    // 2. Execution phases 실행
    executeSimulationPhases();

    // 3. Output buffer 구성
    TaskDataBuffer output(config_.communication.output.size);

    // 3-1. TaskHeader
    TaskHeader* header = output.getHeader();
    header->current_task_id = config_.id;
    header->payload_size = config_.communication.output.size;
    header->sequence_number = task_sequence_++;
    header->timestamp = arrival_time_us;
    header->num_chains = 1;  // SOURCE는 항상 1개

    // 3-2. AccumulatedChain
    AccumulatedChain* chains = output.getChains();
    chains[0].chain_id = config_.chain_ids[0];  // e.g., 5 for detection
    chains[0].start_time = arrival_time_us;

    // 3-3. Payload data
    void* payload = output.getPayload();
    fillOutputPayload(payload, output.getPayloadSize());

    // 4. SHM write
    communicator_->send("", output.data(), output.size());

    // 5. Individual logging
    logIndividualExecution(arrival_time_us);
}
```

**MIDDLE/SINK Task (localization, planner):**
```cpp
void MiddleWorkload::execute() {
    std::vector<AccumulatedChain> all_chains;

    // 1. 모든 inputs에서 데이터 수집
    for (int i = 0; i < num_inputs_; i++) {
        const uint8_t* input_data = communicator_->getInputData(i);

        // Parse TaskHeader
        const TaskHeader* header = reinterpret_cast<const TaskHeader*>(input_data);

        // Parse AccumulatedChain array
        const AccumulatedChain* chains = reinterpret_cast<const AccumulatedChain*>(
            input_data + sizeof(TaskHeader)
        );

        // Collect all chains
        for (uint32_t j = 0; j < header->num_chains; j++) {
            all_chains.push_back(chains[j]);
        }
    }

    // 2. Execution phases 실행
    executeSimulationPhases();

    // 3. Output buffer 구성 (MIDDLE만, SINK는 skip)
    if (config_.type == TaskType::MIDDLE) {
        TaskDataBuffer output(config_.communication.output.size);

        TaskHeader* header = output.getHeader();
        header->num_chains = all_chains.size();
        // ...

        AccumulatedChain* chains = output.getChains();
        memcpy(chains, all_chains.data(), all_chains.size() * sizeof(AccumulatedChain));

        // Send
        communicator_->send("", output.data(), output.size());
    }

    // 4. E2E logging (SINK만)
    if (config_.type == TaskType::SINK) {
        uint64_t completion_time_us = getCurrentTimeMicros();
        for (const auto& chain : all_chains) {
            logger_->logE2E(chain.chain_id, chain.start_time, completion_time_us);
        }
    }
}
```

### 7.2 Architecture별 Execution Phase 실행

```cpp
void executeSimulationPhases() {
    // 환경변수에서 현재 arch 읽기
    std::string arch = Utils::getEnvironmentVariable("ARCH", "aadp");

    // hardware.yaml에서 spec 로드
    HardwareSpec hw_spec = Utils::loadHardwareSpec(arch);

    for (const auto& phase : config_.runtime.execution_phases) {
        // Arch에 맞는 ticks 찾기
        uint64_t ticks = 0;
        for (const auto& at : phase.ticks) {
            if (at.arch == arch) {
                ticks = at.ticks;
                break;
            }
        }

        if (ticks == 0) {
            // 해당 arch에 대한 ticks 없음 → skip or warning
            continue;
        }

        if (phase.type == "CPU") {
            // CPU busy loop
            Utils::delay_cycles(ticks);
        } else if (phase.type == "GPU") {
            // GPU sleep simulation
            double duration_sec = (double)ticks / hw_spec.gpu_frequency_hz;
            uint64_t duration_ns = duration_sec * 1e9;

            struct timespec ts = {
                .tv_sec = (time_t)(duration_ns / 1000000000ULL),
                .tv_nsec = (long)(duration_ns % 1000000000ULL)
            };
            clock_nanosleep(CLOCK_MONOTONIC, 0, &ts, NULL);
        }
    }
}
```

### 7.3 Shared Memory 경로 생성

```cpp
std::string SHMCommunicator::buildSHMPath(const std::string& task_name) {
    std::string base = Utils::getEnvironmentVariable("SHARED_MEMORY_BASE_PATH",
                                                     "/dev/shm/waters2019");

    // task_name을 lowercase로 변환
    std::string task_lower;
    for (char c : task_name) {
        task_lower += std::tolower(c);
    }

    // {base}/{task_name}/data
    return base + "/" + task_lower + "/data";
}
```

**예시:**
- Detection: `/dev/shm/waters2019/detection/data`
- Planner: `/dev/shm/waters2019/planner/data`

---

## 8. 빌드 및 실행 예시

### 빌드
```bash
cd task-runner
./build.sh native
```

### 실행 (Native)
```bash
# 환경변수 설정
export ARCH=aadp
export SHARED_MEMORY_BASE_PATH=/dev/shm/waters2019
export HYPER_PERIOD_MS=6600
export LOGGER_IP=127.0.0.1
export SCHED_TYPE=fifo

# Detection task 실행
export OFFSET_FOR_PHASE_MS=0.0
./build/task-runner --config config/tasks/detection.yaml &

# Planner task 실행
export OFFSET_FOR_PHASE_MS=100.5
./build/task-runner --config config/tasks/planner.yaml &
```

### 실행 (Docker)
```bash
docker-compose up
```

---

## 9. 다음 Context에서 시작할 작업

**Phase 1부터 순차적으로 구현:**

1. ✅ **TaskHeader.h 재작성**
   - `TaskHeader`, `AccumulatedChain` 구조체
   - `TaskDataBuffer` 클래스

2. ✅ **TaskConfig.h 수정**
   - `ArchTicks`, `ExecutionPhase` 수정
   - YAML 파서 업데이트

3. ✅ **Utils 확장**
   - `loadHardwareSpec()` 추가
   - `hardware.yaml` 파서

4. ✅ **SHMCommunicator 구현**
   - C 코드 이식
   - RAII 패턴 적용

이후 순차적으로 Workload, Scheduler, TaskRunner를 구현합니다.

---

**문서 버전**: 1.0
**최종 수정일**: 2025-01-31
**상태**: 구현 준비 완료
