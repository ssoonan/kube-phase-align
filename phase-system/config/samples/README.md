# Phase Daemon ConfigMap 예시 및 테스트

## 파일 구조

```
config/samples/
├── phase-offsets-configmap.yaml              # 실제 WATERS 2019 시스템 예시
├── phase-offsets-test.yaml                   # 테스트용 예시 (다양한 시나리오)
├── phase-offsets-different-hyperperiods.yaml # 다른 hyperperiod 예시
├── TEST_GUIDE.md                             # 테스트 및 검증 가이드
└── README.md                                 # 본 파일
```

## 파일 설명

### 1. phase-offsets-configmap.yaml

**목적**: WATERS 2019 자동운전 시스템의 실제 ConfigMap

**포함 내용**:
- Detection, SFM, Lane, LiDAR 체인의 모든 task
- 실제 phase offset 값 (offset_calculator.go 결과)
- 실제 period 값
- 모든 task의 hyperperiod = 6600ms

**사용 방법**:
```bash
kubectl apply -f phase-offsets-configmap.yaml
```

**특징**:
```yaml
# Phase offset entries
detection: "42000"         # Detection은 42ms 오프셋
lidar-grabber: "35000"     # LiDAR는 35ms 오프셋

# Period entries
detection.period: "200"    # Detection은 200ms 주기
lidar-grabber.period: "33" # LiDAR는 33ms 주기

# Hyperperiod entries [NEW v2.0]
detection.hyperperiod: "6600"     # 6600ms 하이퍼피리어드
lidar-grabber.hyperperiod: "6600" # 동일
```

**검증**:
```bash
# Phase Daemon 로그
[Phase Daemon] Task detection: offset=42000 us, period=200 ms, hyperperiod=6600 ms
[Phase Daemon] Task lidar-grabber: offset=35000 us, period=33 ms, hyperperiod=6600 ms
```

---

### 2. phase-offsets-test.yaml

**목적**: Phase Daemon의 다양한 시나리오 테스트

**포함 시나리오**:

#### Scenario 1: Simple 2-Chain System
```
Chain A (100ms period): Task A1 → Task A2 → Sink
Chain B (50ms period):  Task B1 → Sink
Hyperperiod: 500ms (LCM of 100, 50)
```

**ConfigMap**:
```yaml
# Chain A
task-a1.period: "100"
task-a1.hyperperiod: "500"

# Chain B
task-b1.period: "50"
task-b1.hyperperiod: "500"

# Sink (receives from both)
sink.period: "10"
sink.hyperperiod: "500"
```

**기대 동작**:
- T0 @ 500ms 경계 기준
- task-a1: offset=10ms → T0 = 500s + 10ms
- task-b1: offset=25ms → T0 = 500s + 25ms

#### Scenario 2: Automotive-like System
```
Task structure:
- Perception (33-50ms periods)
- Localization (50ms period)
- Prediction (50ms period)
- Planning (100ms period)
- Control (10ms period, highest frequency)

All hyperperiod: 6600ms
```

**검증 포인트**:
- Control task는 가장 자주 실행되지만 hyperperiod는 동일
- 모든 task가 6600ms 경계에서 동기화

---

### 3. phase-offsets-different-hyperperiods.yaml

**목적**: 서로 다른 hyperperiod를 가진 chain들의 통합 테스트

**시나리오**:
```
Chain A (long):  Task A1 → Task A2 → Sink, hyperperiod=10000ms
Chain B (short): Task B1 → Sink, hyperperiod=5000ms

Sink must handle both chains with different hyperperiods
```

**ConfigMap**:
```yaml
# Chain A: 10-second hyperperiod
task-a1.hyperperiod: "10000"
task-a2.hyperperiod: "10000"

# Chain B: 5-second hyperperiod
task-b1.hyperperiod: "5000"

# Sink: uses maximum = 10000ms
sink.hyperperiod: "10000"
```

**기대 동작**:
- 5000ms는 10000ms의 배수이므로 LCM = 10000ms
- Sink는 10000ms 경계에서 모든 input 수신 가능
- Task B1도 5000ms 경계마다 실행되지만, 10000ms에도 정렬됨

---

## Phase Daemon 구현 체크리스트

### ConfigMap 로드 (loadConfigMap 메서드)

```go
for key, value := range configMap.Data {
    // 1. Period 엔트리 처리
    if strings.HasSuffix(key, ".period") {
        taskName := strings.TrimSuffix(key, ".period")
        d.periods[taskName], _ = strconv.Atoi(value)
    }
    // 2. Hyperperiod 엔트리 처리 [NEW v2.0]
    else if strings.HasSuffix(key, ".hyperperiod") {
        taskName := strings.TrimSuffix(key, ".hyperperiod")
        d.hyperperiods[taskName], _ = strconv.Atoi(value)  // ← 필수
    }
    // 3. Offset 엔트리 처리 (접미사 없음)
    else {
        d.offsets[key], _ = strconv.Atoi(value)
    }
}
```

### 클라이언트 요청 처리 (handleClient 메서드)

```go
func (d *PhaseDaemon) handleClient(conn net.Conn) {
    // 1. Task name 추출
    taskName := strings.TrimRight(string(request), "\x00")

    // 2. 3개 값 조회
    d.offsetsMutex.RLock()
    phaseOffsetUs, hasOffset := d.offsets[taskName]
    periodMs, hasPeriod := d.periods[taskName]
    hyperperiodMs, hasHyperperiod := d.hyperperiods[taskName]  // ← NEW
    d.offsetsMutex.RUnlock()

    // 3. 모든 값이 있는지 확인
    if !hasOffset || !hasPeriod || !hasHyperperiod {
        response := protocol.NewPhaseDaemonErrorResponse()
        d.sendResponse(conn, response)
        return
    }

    // 4. T0 계산 (hyperperiodMs 파라미터 추가)
    tvSec, tvNsec := d.calculateActivationTime(
        phaseOffsetUs,   // microseconds
        periodMs,        // milliseconds
        hyperperiodMs,   // milliseconds [NEW]
    )

    // 5. 응답 전송
    response := protocol.NewPhaseDaemonResponse(tvSec, tvNsec)
    d.sendResponse(conn, response)
}
```

### T0 계산 (calculateActivationTime 메서드)

```go
func (d *PhaseDaemon) calculateActivationTime(
    phaseOffsetUs int,    // microseconds
    periodMs int,         // milliseconds
    hyperperiodMs int,    // milliseconds [NEW]
) (uint64, uint64) {
    // 현재 시각
    now := time.Now()
    nowUs := int64(now.Unix())*1000000 + int64(now.Nanosecond())/1000

    // 단위 변환
    periodUs := int64(periodMs) * 1000
    hyperPeriodUs := int64(hyperperiodMs) * 1000

    // 1. 다음 hyperperiod 경계 계산
    hyperperiodBase := ((nowUs / hyperPeriodUs) + 1) * hyperPeriodUs

    // 2. Candidate time 계산
    candidateTimeUs := hyperperiodBase + int64(phaseOffsetUs)

    // 3. 다음 activation 시점 계산
    timeDiff := candidateTimeUs - nowUs
    var nextActivationUs int64
    if timeDiff > 0 {
        k := (timeDiff + periodUs - 1) / periodUs
        nextActivationUs = candidateTimeUs - k*periodUs
    } else {
        k := (nowUs - candidateTimeUs + periodUs) / periodUs
        nextActivationUs = candidateTimeUs + k*periodUs
    }

    // 4. us → sec/nsec 변환
    tvSec := uint64(nextActivationUs / 1000000)
    tvNsec := uint64((nextActivationUs % 1000000) * 1000)

    return tvSec, tvNsec
}
```

---

## 테스트 실행

### Quick Start

```bash
# 1. 기본 ConfigMap 적용
kubectl apply -f phase-offsets-configmap.yaml

# 2. Phase Daemon 배포
kubectl apply -f ../daemon/daemonset.yaml

# 3. 로그 확인
kubectl logs -f daemonset/phase-daemon

# 4. Task Pod에서 T0 요청 (예시)
# FIFOScheduler가 자동으로 요청함

# 5. 검증
# Phase Daemon 로그에 계산 결과 표시되어야 함
```

### 상세 테스트

[TEST_GUIDE.md](./TEST_GUIDE.md) 참조

---

## 체인별 Hyperperiod 결정 규칙

| 상황 | Hyperperiod 결정 | 예시 |
|------|-----------------|------|
| 단일 체인 | 해당 체인의 hyperperiod | Detection chain: 6600ms |
| 다중 체인 SINK | 모든 체인의 최대값 | Planner (1,3,4,5): max(6600,6600,6600,6600)=6600ms |
| 서로 다른 hyperperiod | LCM 또는 최대값 | Chain A(10s) + Chain B(5s): LCM(10,5)=10s |

**규칙**:
- 같은 시스템 내 모든 chain은 동일한 hyperperiod 권장
- 다른 경우 가장 긴 hyperperiod 사용 (안전)
- Phase Controller가 최종 결정

---

## 단위 정리

| 항목 | 단위 | ConfigMap | Phase Daemon 내부 |
|------|------|-----------|------------------|
| Phase offset | microseconds (us) | `"42000"` | `42000` (int) |
| Period | milliseconds (ms) | `"200"` | `200` (int) |
| Hyperperiod | milliseconds (ms) | `"6600"` | `6600` (int) |
| T0 (seconds) | seconds | - | `1700000006` (uint64) |
| T0 (nanoseconds) | nanoseconds | - | `42000000` (uint64) |

**변환**:
```
1 second = 1,000,000 microseconds
1 second = 1,000 milliseconds
1 millisecond = 1,000 microseconds
1 nanosecond = 0.001 microseconds
```

---

## 문제 해결

### ConfigMap에서 값을 로드하지 못함

**증상**: Phase Daemon 로그에 "Task not found" 에러

**원인**: `.hyperperiod` 엔트리 누락

**해결**:
```bash
# ConfigMap 확인
kubectl get configmap phase-offsets -o yaml

# 모든 task가 {taskName}.hyperperiod 엔트리를 가져야 함
# 예: detection.hyperperiod: "6600"
```

### T0 계산이 예상과 다름

**증상**: T0이 하이퍼피리어드 경계에 정렬되지 않음

**원인**: hyperperiod 값이 잘못됨

**해결**:
```bash
# Phase Daemon 로그에서 hyperperiodMs 값 확인
[Phase Daemon] Task X: hyperperiodMs=6600

# 예상 T0: 6600ms 경계 + offset
# 예: 6600ms @ T0=6.000s + 42000us @ offset → T0=6.042s
```

### ConfigMap 변경이 감지되지 않음

**증상**: ConfigMap 수정 후 Daemon이 여전히 이전 값 사용

**원인**: Watch goroutine 오류

**해결**:
```bash
# Phase Daemon 재시작
kubectl rollout restart daemonset/phase-daemon

# 로그 확인
kubectl logs -f daemonset/phase-daemon | grep "ConfigMap"
```

---

## 참고 자료

- [DESIGN_SPECIFICATION.md](../../../DESIGN_SPECIFICATION.md) - 섹션 14.5, 14.6
- [claude.md](../../../claude.md) - Phase Daemon 구현 가이드
- [TEST_GUIDE.md](./TEST_GUIDE.md) - 상세 테스트 가이드

---

## 버전 히스토리

### v1.0 (이전)
- offset, period 엔트리만 지원
- 하드코딩된 hyperperiodMs=6600

### v2.0 (현재)
- **hyperperiod 엔트리 추가** ← 주요 변경사항
- 각 task별 chain의 hyperperiod 동적 로드
- T0 계산에 task별 hyperperiod 사용
- 다양한 hyperperiod을 가진 chain 지원

