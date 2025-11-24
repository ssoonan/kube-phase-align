# Phase System Implementation Guide (phase-system/)

## 개요

본 문서는 `phase-system/` 디렉토리의 Kubebuilder 기반 Phase Controller 및 Phase Daemon 구현 가이드입니다.

**중요**: 모든 설계 상세사항은 [DESIGN_SPECIFICATION.md](./DESIGN_SPECIFICATION.md) **섹션 14. Phase System Architecture (v7.0)**에 기록되어 있습니다.
구현 시 해당 섹션을 먼저 읽고 진행하세요.

## 프로젝트 구조

```
phase-system/
├── api/v1/
│   ├── realtime_types.go           # ✅ CRD 정의 (구현 필요)
│   ├── realtime_webhook.go         # Webhook (선택사항)
│   └── groupversion_info.go
├── cmd/
│   ├── controller/
│   │   └── main.go                 # ✅ Controller entry point (구현 필요)
│   └── daemon/
│       └── main.go                 # ✅ Phase daemon entry point (구현 필요)
├── internal/controller/
│   ├── realtime_controller.go      # ✅ RealtimeReconciler (구현 필요)
│   └── suite_test.go
├── pkg/
│   ├── protocol/
│   │   └── types.go                # ✅ UDS protocol types (구현 필요)
│   └── phase/
│       ├── offset_calculator.go    # ✅ Phase 계산 로직 (구현 필요)
│       └── daemon.go               # ✅ Daemon 로직 (구현 필요)
├── config/
│   ├── crd/                        # CRD manifests
│   ├── controller/                 # Controller deployment
│   ├── daemon/                     # ✅ DaemonSet manifest (구현 필요)
│   └── samples/
├── Dockerfile.controller           # ✅ Controller 이미지 (구현 필요)
├── Dockerfile.daemon               # ✅ Daemon 이미지 (구현 필요)
├── Makefile                        # ✅ 멀티 바이너리 빌드 (구현 필요)
└── go.mod / go.sum
```

## 구현 체크리스트

### Phase 1: CRD 정의

- [ ] **api/v1/realtime_types.go** 수정
  - RealtimeSpec 정의:
    - TaskName (string, required)
    - Period (int32, milliseconds, 1-10000)
    - Dependencies ([]string, optional)
    - WCET (float64, required)
    - WCRT (*float64, optional)
    - Priority (*int32, optional)
  - RealtimeStatus 정의:
    - Phase (string)
    - PhaseOffsetMicros (int64)
    - LastCalculationTime (*metav1.Time)
    - Conditions ([]metav1.Condition)
  - Kubebuilder 마커 추가

**참고**: DESIGN_SPECIFICATION.md 섹션 14.3 참조

### Phase 2: Controller 구현

- [ ] **internal/controller/realtime_controller.go** 구현
  - RealtimeReconciler 구조체 정의
  - Reconcile() 메서드 구현:
    1. Realtime CRD 로드
    2. 모든 Realtime CRD 수집 (DAG 구성)
    3. TaskSpec 배열로 변환
    4. Phase offset 계산 (offset_calculator.go 사용)
    5. ConfigMap 생성/업데이트 (phase-offsets)
    6. Status 업데이트
  - 헬퍼 메서드:
    - convertToTaskSpecs() - Realtime CRD → TaskSpec 변환
    - convertOffsetsToConfigMap() - map[string]int → ConfigMap Data
    - updateStatus() - Status 업데이트

**참고**: DESIGN_SPECIFICATION.md 섹션 14.4 참조

### Phase 3: Protocol 정의

- [ ] **pkg/protocol/types.go** 생성
  ```go
  type PhaseDaemonRequest struct {
      TaskName [32]byte
  }

  type PhaseDaemonResponse struct {
      TvSec    uint64
      TvNsec   uint64
      Status   int32
      Reserved uint32
  }
  ```

**참고**: DESIGN_SPECIFICATION.md 섹션 13.3 참조

### Phase 4: Phase Offset 계산

- [ ] **pkg/phase/offset_calculator.go** 구현
  - 기존 `taskchain-scheduler/internal/scheduler/offset_calculator.go`의 로직 임포트
  - OptimalOffsetCalculator 구조체 사용
  - CalculateOffsets() 메서드 호출
  - map[string]int 반환 (task_name → offset_us)

### Phase 5: Phase Daemon 구현

- [ ] **cmd/daemon/main.go** 구현
  - PhaseDaemon 구조체 정의:
    - `offsets map[string]int` - task_name → phase_offset_us
    - `periods map[string]int` - task_name → period_ms
    - `hyperperiods map[string]int` - task_name → hyperperiod_ms (NEW)
  - Start() 메서드:
    - Kubernetes client 초기화
    - ConfigMap Watcher 시작 (goroutine)
    - UDS 서버 시작
  - watchConfigMap() - ConfigMap 감시 및 메모리 캐시 업데이트
  - startUDSServer() - UDS 서버 시작
  - handleClient() - 클라이언트 요청 처리:
    - task_name으로부터 phaseOffsetUs, periodMs, hyperperiodMs 조회
  - calculateActivationTime(phaseOffsetUs, periodMs, hyperperiodMs) - T0 계산:
    1. 다음 hyperperiod 경계 계산
    2. Phase offset 적용
    3. 현재 이후의 가장 가까운 activation 시점 찾기
    4. us → sec/nsec 분리

**참고**: DESIGN_SPECIFICATION.md 섹션 14.5 참조

### Phase 6: Kubernetes 배포 매니페스트

- [ ] **config/daemon/daemonset.yaml** 생성
  ```yaml
  apiVersion: apps/v1
  kind: DaemonSet
  metadata:
    name: phase-daemon
  spec:
    # hostPID: true (필요시)
    # /dev/shm 마운트
    # Kubernetes client credentials
  ```

- [ ] **config/daemon/rbac.yaml** 생성
  - ServiceAccount
  - ClusterRole (ConfigMap watch 권한)
  - ClusterRoleBinding

**참고**: DESIGN_SPECIFICATION.md 섹션 14.8.3 참조

### Phase 7: Docker 이미지

- [ ] **Dockerfile.controller** 생성
- [ ] **Dockerfile.daemon** 생성

### Phase 8: 빌드 설정

- [ ] **Makefile** 수정
  - Controller 바이너리 빌드 타겟 추가
  - Daemon 바이너리 빌드 타겟 추가
  - 멀티 스테이지 빌드

### Phase 9: 통합 테스트

- [ ] Realtime CRD 배포
- [ ] Phase Controller 배포
- [ ] ConfigMap 자동 생성 확인
- [ ] Phase Daemon DaemonSet 배포
- [ ] Task Pod에서 UDS 쿼리 테스트
- [ ] T0 계산 정확성 검증

## 주요 구현 포인트

### 1. ConfigMap 데이터 구조 (v2.0)

**변경사항**: `hyperperiod` 엔트리 추가됨

```yaml
data:
  # Phase offset entries (microseconds) - Uses ".phase" suffix
  detection.phase: "42000"
  lidar-grabber.phase: "35000"
  localization.phase: "28000"
  ekf.phase: "20000"
  sfm.phase: "15000"
  lane.phase: "10000"
  planner.phase: "0"

  # Period entries (milliseconds) - Uses ".period" suffix
  detection.period: "200"
  lidar-grabber.period: "33"
  localization.period: "33"
  ekf.period: "33"
  sfm.period: "100"
  lane.period: "100"
  planner.period: "15"

  # Hyperperiod entries (milliseconds) ← NEW - Uses ".hyperperiod" suffix
  # Task가 속한 chain의 hyperperiod
  detection.hyperperiod: "6600"
  lidar-grabber.hyperperiod: "6600"
  localization.hyperperiod: "6600"
  ekf.hyperperiod: "6600"
  sfm.hyperperiod: "6600"
  lane.hyperperiod: "6600"
  planner.hyperperiod: "6600"
```

**주의**:
- Phase offset: `taskName.phase` (접미사: `.phase`)
- Period: `taskName.period` (접미사: `.period`)
- Hyperperiod: `taskName.hyperperiod` (접미사: `.hyperperiod`)
- 같은 chain에 속한 task들은 동일한 hyperperiod 사용
- Planner처럼 여러 chain의 SINK인 task는 가장 긴 hyperperiod 사용
- Phase Controller가 ConfigMap 생성 시 해당 정보 포함

### 2. Reconcile 플로우

```
CRD 생성/수정
    ↓
RealtimeReconciler.Reconcile()
    ↓
1. 모든 Realtime CRD 수집
2. TaskSpec 배열 변환
3. OptimalOffsetCalculator.CalculateOffsets()
4. ConfigMap phase-offsets 업데이트
5. Status.PhaseOffsetMicros 저장
    ↓
Phase Daemon Watch 감지
    ↓
메모리 캐시 업데이트
```

### 3. T0 계산식 (Daemon에서) (v2.0)

**변경사항**: hyperperiodMs 파라미터 추가됨

```go
func (d *PhaseDaemon) calculateActivationTime(
    phaseOffsetUs int,    // microseconds
    periodMs int,         // milliseconds
    hyperperiodMs int,    // milliseconds (task's chain's hyperperiod)
) (uint64, uint64) {
    // 1. 다음 hyperperiod 경계 계산
    base_time_us = (⌊now_us / hyperperiod_us⌋ + 1) × hyperperiod_us

    // 2. Phase offset 적용
    candidate_time_us = base_time_us + phase_offset_us

    // 3. 현재 이후의 가장 가까운 activation 시점 찾기
    if candidate_time_us > now_us:
        k = ⌈(candidate_time_us - now_us) / period_us⌉
        next_activation_us = candidate_time_us - k × period_us
    else:
        k = (now_us - candidate_time_us + period_us) / period_us
        next_activation_us = candidate_time_us + k × period_us

    // 4. microseconds → seconds/nanoseconds 분리
    tv_sec = next_activation_us / 1,000,000
    tv_nsec = (next_activation_us % 1,000,000) × 1,000
}
```

**ConfigMap 파싱 (switch case)**:
```go
for key, value := range configMap.Data {
    var taskName string
    var entryType string

    // Determine entry type by suffix
    if strings.HasSuffix(key, ".phase") {
        entryType = "phase"
        taskName = strings.TrimSuffix(key, ".phase")
    } else if strings.HasSuffix(key, ".period") {
        entryType = "period"
        taskName = strings.TrimSuffix(key, ".period")
    } else if strings.HasSuffix(key, ".hyperperiod") {
        entryType = "hyperperiod"
        taskName = strings.TrimSuffix(key, ".hyperperiod")
    } else {
        continue
    }

    // Parse and store
    intValue, _ := strconv.Atoi(value)
    switch entryType {
    case "phase":
        d.offsets[taskName] = intValue
    case "period":
        d.periods[taskName] = intValue
    case "hyperperiod":
        d.hyperperiods[taskName] = intValue
    }
}
```

**주의**:
- `hyperperiodMs`는 ConfigMap에서 `task_name.hyperperiod` 엔트리로부터 로드됨
- 각 task마다 자신이 속한 chain의 hyperperiod 정보를 가져야 함
- Planner 같은 경우 여러 chain에 속하므로 가장 긴 hyperperiod 사용

### 4. 환경변수

**전역 설정 (ConfigMap)**:
```
USE_PHASE_DAEMON=1
HYPER_PERIOD_MS=6600
PHASE_DAEMON_SOCKET=/dev/shm/phase-daemon.sock
```

**Task별 설정 (Pod)**:
```
TASK_NAME=detection  (pod label에서 자동 주입)
```

## 참고 자료

- **설계 문서**: [DESIGN_SPECIFICATION.md](./DESIGN_SPECIFICATION.md) 섹션 13-14
- **기존 offset 계산**: `/taskchain-scheduler/internal/scheduler/offset_calculator.go`
- **Phase Daemon Protocol**: DESIGN_SPECIFICATION.md 섹션 13.3
- **Kubebuilder 문서**: https://book.kubebuilder.io

## 구현 순서 추천

1. **Protocol 정의** (pkg/protocol/types.go) - 가장 간단
2. **CRD 정의** (api/v1/realtime_types.go) - kubebuilder 마커 주의
3. **Offset 계산** (pkg/phase/offset_calculator.go) - 기존 코드 임포트
4. **Controller** (internal/controller/realtime_controller.go) - 핵심 로직
5. **Phase Daemon** (cmd/daemon/main.go) - 복잡함
6. **배포 매니페스트** (config/daemon/) - 테스트 필요
7. **Docker/Makefile** - 마지막 통합

## 주의사항

- [ ] offset_calculator.go는 **임포트 패스 수정** 필요 (상대 경로 → full path)
- [ ] ConfigMap 데이터는 **string 타입** (int 아님)
- [ ] T0 계산 시 **microsecond 정밀도 유지**
- [ ] UDS socket path: `/dev/shm/phase-daemon.sock` (고정)
- [ ] Daemon은 **DaemonSet** (Deployment 아님)
- [ ] Kubernetes watch는 **goroutine**에서 실행

## 문서 버전

- **작성일**: 2025-11-12
- **상태**: 설계 완료, 구현 단계 시작
- **다음 단계**: Phase System 구현 시작
