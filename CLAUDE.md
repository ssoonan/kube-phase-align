# Phase System Implementation Guide (phase-system/)

## 개요

본 문서는 `phase-system/` 디렉토리의 Phase Daemon 및 LD_PRELOAD Hook 구현 가이드입니다.

**최종 업데이트**: 2026-01-01
**구현 상태**: Phase Daemon 및 Hook 구현 완료 ✅

---

## 시스템 아키텍처 개요

```
┌─────────────────────┐         ┌──────────────────────┐
│  Phase Daemon       │         │  Task Container      │
│  (Go Process)       │◄────────┤  + libphase_hook.so  │
│                     │  UDS    │  (LD_PRELOAD)        │
│  - ConfigMap Watch  │         │                      │
│  - UDS Server       │         │  1. First call:      │
│  - T0 Calculation   │         │     Query daemon     │
│  - Phase Offset     │         │     Store offset     │
└─────────────────────┘         │  2. Subsequent:      │
                                │     Apply offset     │
                                └──────────────────────┘
```

---

## Phase Daemon (daemon/main.go)

### 구현 완료 사항 ✅

#### 1. Protocol (pkg/protocol/types.go)

**Request**: 32 bytes
```go
type PhaseDaemonRequest struct {
    TaskName [32]byte  // Task name (null-terminated)
}
```

**Response**: 32 bytes
```go
type PhaseDaemonResponse struct {
    TvSec    uint64  // Absolute time (seconds) - 8 bytes
    TvNsec   uint64  // Absolute time (nanoseconds) - 8 bytes
    Status   int32   // 0=success, -1=error - 4 bytes
    Reserved uint32  // Alignment padding - 4 bytes
    Phase    uint64  // Phase offset in nanoseconds - 8 bytes
}
```

**주요 변경사항**:
- ResponseSize: 24 → 32 bytes (Phase 필드 추가)
- Phase offset을 nanoseconds 단위로 전송

#### 2. Daemon 구현 (cmd/daemon/main.go)

**PhaseDaemon 구조체**:
```go
type PhaseDaemon struct {
    clientset    *kubernetes.Clientset
    namespace    string

    // In-memory cache
    offsetsMutex sync.RWMutex
    offsets      map[string]int  // task_name -> phase_offset_us
    periods      map[string]int  // task_name -> period_ms
    hyperperiods map[string]int  // task_name -> hyperperiod_ms

    socketPath   string
    mockMode     bool
    done         chan struct{}
}
```

**주요 기능**:
- ConfigMap watcher (phase-offsets)
- UDS server (/dev/shm/phase-daemon.sock)
- T0 계산 (hyperperiod 기반)
- Phase offset 전송

**T0 계산 알고리즘**:
```go
func (d *PhaseDaemon) calculateActivationTime(phaseOffsetUs, periodMs, hyperperiodMs int) (uint64, uint64) {
    nowUs := getCurrentTimeUs()

    // 1. 다음 hyperperiod 경계
    hyperperiodUs := int64(hyperperiodMs) * 1000
    hyperperiodBase := ((nowUs / hyperperiodUs) + 1) * hyperperiodUs

    // 2. Phase offset 적용
    candidateTimeUs := hyperperiodBase + int64(phaseOffsetUs)

    // 3. 현재 이후의 가장 가까운 activation 시점
    if candidateTimeUs > nowUs {
        k := (candidateTimeUs - nowUs) / periodUs
        nextActivationUs := candidateTimeUs - k*periodUs
    } else {
        k := (nowUs - candidateTimeUs + periodUs) / periodUs
        nextActivationUs := candidateTimeUs + k*periodUs
    }

    // 4. Convert to sec/nsec
    tvSec := nextActivationUs / 1,000,000
    tvNsec := (nextActivationUs % 1,000,000) * 1,000

    return tvSec, tvNsec
}
```

**Response 생성**:
```go
// Phase offset을 nanoseconds로 변환
phaseOffsetNs := uint64(phaseOffsetUs) * 1000

response := protocol.NewPhaseDaemonResponse(tvSec, tvNsec, phaseOffsetNs)
d.sendResponse(conn, response)
```

#### 3. Mock Mode (Standalone Testing)

**실행 방법**:
```bash
./bin/phase-daemon --mock \
    --mock-config "test-task:500000:100:6600,detection:42000:200:6600" \
    --socket /dev/shm/phase-daemon.sock
```

**Config 형식**: `task_name:phase_us:period_ms:hyperperiod_ms`

---

## LD_PRELOAD Hook (hooks/)

### 구현 완료 사항 ✅

#### 1. Phase Client (phase_client.c/h)

**함수 시그니처**:
```c
int query_phase_daemon(const char *task_name,
                      struct timespec *t0,
                      uint64_t *phase_offset_ns);
```

**Protocol 구조체** (C):
```c
#pragma pack(push, 1)
struct PhaseDaemonRequest {
    char task_name[32];
};

struct PhaseDaemonResponse {
    uint64_t tv_sec;
    uint64_t tv_nsec;
    int32_t status;
    uint32_t reserved;
    uint64_t phase;  // Phase offset in nanoseconds
};
#pragma pack(pop)
```

**통신 흐름**:
1. UDS 연결 (`/dev/shm/phase-daemon.sock`)
2. Request 전송 (32 bytes)
3. Response 수신 (32 bytes)
4. T0 및 phase offset 추출
5. 재시도 로직 (최대 3회, 100ms 간격)

#### 2. Clock Nanosleep Hook (libphase_hook.c)

**Thread-local Storage**:
```c
static __thread bool phase_aligned = false;
static __thread uint64_t stored_phase_offset_ns = 0;
```

**첫 번째 호출 (Phase Alignment)**:
```c
if (!phase_aligned) {
    phase_aligned = true;

    // 1. Task name 가져오기
    const char *task_name = getenv("TASK_NAME");

    // 2. Daemon에 쿼리
    struct timespec t0;
    uint64_t phase_offset_ns = 0;
    query_phase_daemon(task_name, &t0, &phase_offset_ns);

    // 3. Phase offset 저장
    stored_phase_offset_ns = phase_offset_ns;

    // 4. T0까지 sleep
    original_clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t0, NULL);
}
```

**이후 호출 (Phase Offset 적용)**:
```c
if (phase_aligned && (flags & TIMER_ABSTIME) && stored_phase_offset_ns > 0) {
    // 1. 조정된 시간 계산
    struct timespec adjusted_request;
    adjusted_request.tv_sec = request->tv_sec;
    adjusted_request.tv_nsec = request->tv_nsec + stored_phase_offset_ns;

    // 2. Nanosecond overflow 처리
    if (adjusted_request.tv_nsec >= 1000000000L) {
        adjusted_request.tv_sec += adjusted_request.tv_nsec / 1000000000L;
        adjusted_request.tv_nsec %= 1000000000L;
    }

    // 3. 조정된 시간으로 sleep
    return original_clock_nanosleep(clock_id, flags, &adjusted_request, remain);
}
```

#### 3. Debug Logging 시스템

**로깅 매크로** (phase_client.h):
```c
// CRITICAL: 항상 출력 (에러, 치명적 문제)
#define CRITICAL_LOG(fmt, ...) \
    fprintf(stderr, "[PhaseHook] " fmt, ##__VA_ARGS__)

// DEBUG: PHASE_HOOK_DEBUG=1 일 때만 출력
#define DEBUG_LOG(fmt, ...) do { \
    static int debug_enabled = -1; \
    if (debug_enabled == -1) { \
        const char *env = getenv("PHASE_HOOK_DEBUG"); \
        debug_enabled = (env != NULL && env[0] != '0'); \
    } \
    if (debug_enabled) { \
        fprintf(stderr, "[PhaseHook] " fmt, ##__VA_ARGS__); \
    } \
} while(0)
```

**로그 분류**:
- **CRITICAL** (항상 출력):
  - TASK_NAME 미설정
  - Daemon 연결 실패 (모든 재시도 후)
  - Daemon 에러 응답
  - Fatal 에러

- **DEBUG** (PHASE_HOOK_DEBUG=1 시에만):
  - Initialization
  - Daemon 연결 성공
  - T0 및 phase offset 수신
  - Phase offset 적용
  - 재시도 메시지

**성능 특성**:
- Production (debug OFF): Static variable 캐싱으로 단 1번의 if 체크 → **Zero overhead**
- Debug (debug ON): 모든 로그 출력 → 디버깅 전용

---

## 빌드 및 실행

### 1. Daemon 빌드

```bash
cd phase-system
go build -o bin/phase-daemon ./cmd/daemon
```

### 2. Hook 빌드

```bash
cd phase-system/hooks
make clean && make hook
```

**빌드 결과**:
- `libphase_hook.so` (17KB)

### 3. 실행 방법

#### Production 모드 (최고 성능)
```bash
# Daemon 실행 (Kubernetes 또는 standalone)
./bin/phase-daemon --namespace=default --socket=/dev/shm/phase-daemon.sock

# Task 실행 (로깅 없음)
LD_PRELOAD=/opt/nri/hooks/libphase_hook.so \
TASK_NAME=detection \
/app/main
```

#### Debug 모드 (상세 로그)
```bash
# Task 실행 (모든 로그 출력)
PHASE_HOOK_DEBUG=1 \
LD_PRELOAD=/opt/nri/hooks/libphase_hook.so \
TASK_NAME=detection \
/app/main
```

**출력 예시** (Debug 모드):
```
[PhaseHook] Initialized: original clock_nanosleep found
[PhaseHook] First clock_nanosleep() call detected for task: detection
[PhaseHook] Connected to phase daemon at /dev/shm/phase-daemon.sock
[PhaseHook] Received T0 from daemon: 7253.800000000, Phase offset: 500000000 ns
[PhaseHook] Phase alignment: sleeping until T0=7253.800000000, stored phase offset=500000000 ns
[PhaseHook] Phase alignment complete
[PhaseHook] Applying phase offset: 7254.770017307 -> 7255.270017307 (offset=500000000 ns)
```

---

## ConfigMap 구조 (v2.0)

```yaml
apiVersion: v1
kind: ConfigMap
metadata:
  name: phase-offsets
  namespace: default
data:
  # Phase offset (microseconds) - .phase suffix
  detection.phase: "42000"
  lidar-grabber.phase: "35000"
  localization.phase: "28000"
  ekf.phase: "20000"
  sfm.phase: "15000"
  lane.phase: "10000"
  planner.phase: "0"

  # Period (milliseconds) - .period suffix
  detection.period: "200"
  lidar-grabber.period: "33"
  localization.period: "33"
  ekf.period: "33"
  sfm.period: "100"
  lane.period: "100"
  planner.period: "15"

  # Hyperperiod (milliseconds) - .hyperperiod suffix
  detection.hyperperiod: "6600"
  lidar-grabber.hyperperiod: "6600"
  localization.hyperperiod: "6600"
  ekf.hyperperiod: "6600"
  sfm.hyperperiod: "6600"
  lane.hyperperiod: "6600"
  planner.hyperperiod: "6600"
```

---

## 테스트

### Unit Test (Mock Mode)

```bash
# 1. Daemon 시작
./bin/phase-daemon --mock \
    --mock-config "test-task:500000:100:6600" \
    --socket /dev/shm/phase-daemon-test.sock

# 2. Hook 빌드
cd hooks
make hook

# 3. 테스트 실행 (Production)
LD_PRELOAD=./libphase_hook.so TASK_NAME=test-task ./test_hook

# 4. 테스트 실행 (Debug)
PHASE_HOOK_DEBUG=1 LD_PRELOAD=./libphase_hook.so TASK_NAME=test-task ./test_hook
```

### 검증 포인트

1. ✅ **첫 호출**: Phase offset이 daemon으로부터 수신되고 저장됨
2. ✅ **이후 호출**: TIMER_ABSTIME에 phase offset이 적용됨
3. ✅ **Overflow 처리**: Nanosecond overflow가 올바르게 처리됨
4. ✅ **Debug 모드**: 환경변수로 로깅 on/off 제어 가능
5. ✅ **Zero overhead**: Production 모드에서 로깅 부하 없음

---

## 핵심 파일 목록

### Go (Daemon)
1. `pkg/protocol/types.go` - UDS protocol 정의 (32 bytes request/response)
2. `cmd/daemon/main.go` - Phase daemon 구현
   - ConfigMap watcher
   - UDS server
   - T0 calculation
   - Phase offset transmission

### C (Hook)
3. `hooks/phase_client.h` - Logging macros, function declarations
4. `hooks/phase_client.c` - UDS client, daemon communication
5. `hooks/libphase_hook.c` - clock_nanosleep hooking, phase offset application

---

## 주요 개선사항 (v2.0)

### 1. Phase Offset Application (첫 호출 이후)
- **이전**: 첫 호출 시에만 T0까지 sleep, 이후 호출은 passthrough
- **현재**: 첫 호출 시 T0 + phase offset 저장, 이후 모든 TIMER_ABSTIME 호출에 offset 적용
- **효과**: Phase coherence 유지 (모든 job에서 phase alignment 보장)

### 2. Debug Logging 시스템
- **이전**: 모든 로그가 무조건 출력 → 성능 저하
- **현재**: PHASE_HOOK_DEBUG=1 환경변수로 제어
  - Production: Zero overhead (static variable 캐싱)
  - Debug: 상세 로그 출력
- **효과**: 실시간 성능에 영향 없이 production 사용 가능

### 3. Protocol 개선
- **이전**: Response 24 bytes (Phase 필드 없음)
- **현재**: Response 32 bytes (Phase 필드 추가, 8 bytes)
- **효과**: Phase offset을 nanoseconds 단위로 정확히 전달

---

## 알려진 제약사항

1. **Socket Path**: 현재 `/dev/shm/phase-daemon-test.sock` 하드코딩 (테스트용)
   - Production: `/dev/shm/phase-daemon.sock` 사용
   - 환경변수로 변경 가능하도록 개선 필요

2. **Thread Safety**: Thread-local storage 사용
   - 각 스레드마다 독립적인 phase offset 저장
   - Multi-threaded task는 각 스레드가 개별적으로 alignment 수행

3. **TIMER_ABSTIME Only**: Relative sleep은 phase offset 미적용
   - `flags & TIMER_ABSTIME` 체크 필수

---

## 향후 개선 계획

- [ ] Socket path 환경변수화
- [ ] Kubernetes Controller 구현 (CRD 기반)
- [ ] Metrics 수집 (phase alignment 통계)
- [ ] Multi-daemon 지원 (HA)
- [ ] Webhook validation (CRD)

---

## 참고 문서

- **상위 문서**: `/WATERS2019toLinux/CLAUDE.md` (전체 프로젝트 아키텍처)
- **설계 문서**: `DESIGN_SPECIFICATION.md` (상세 설계 - 작성 예정)
- **Kubebuilder**: https://book.kubebuilder.io (Controller 구현 시)

---

**Last Updated**: 2026-01-01
**Status**: Phase Daemon & Hook Implementation Complete ✅
