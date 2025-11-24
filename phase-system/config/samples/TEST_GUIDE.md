# Phase Daemon ConfigMap 테스트 가이드

## 개요

Phase Daemon이 ConfigMap으로부터 task별 phase, period, hyperperiod을 올바르게 로드하고, T0를 정확히 계산하는지 테스트하는 가이드입니다.

## 1. 기본 ConfigMap 적용

### Step 1: ConfigMap 생성

```bash
# 기본 예시 (WATERS 2019)
kubectl apply -f phase-offsets-configmap.yaml

# 확인
kubectl get configmap phase-offsets -o yaml
```

**예상 출력**:
```yaml
data:
  detection: "42000"
  detection.period: "200"
  detection.hyperperiod: "6600"
  lidar-grabber: "35000"
  lidar-grabber.period: "33"
  lidar-grabber.hyperperiod: "6600"
  # ... 더 많은 엔트리
```

### Step 2: Phase Daemon 로그 확인

```bash
kubectl logs -f deployment/phase-daemon
```

**예상 로그**:
```
[Phase Daemon] Loaded 7 phase offsets and 7 task periods from ConfigMap
[Phase Daemon] Loaded 7 hyperperiods from ConfigMap
[Phase Daemon] Offsets: map[detection:42000 lidar-grabber:35000 ...]
[Phase Daemon] Periods: map[detection:200 lidar-grabber:33 ...]
[Phase Daemon] Hyperperiods: map[detection:6600 lidar-grabber:6600 ...]
```

## 2. Task별 T0 계산 검증

### 테스트 케이스 1: Detection Task

**요청**: `detection` task의 T0 계산

**검증 포인트**:
1. Phase offset: `42000 us` (ConfigMap에서 로드)
2. Period: `200 ms` (ConfigMap에서 로드)
3. Hyperperiod: `6600 ms` (ConfigMap에서 로드)
4. T0 계산 결과: 현재 시각 이후, 하이퍼피리어드 경계 + 42ms 근처

**수동 검증**:
```bash
# Phase Daemon mock 모드로 실행 (로컬 테스트)
./build/phase-daemon --mock --config phase-offsets-configmap.yaml

# 로그에서 검증
# [Phase Daemon] Task detection: offset=42000 us, period=200 ms, hyperperiod=6600 ms
# [Phase Daemon] Calculated T0 = X.042000 (sec.nsec)
```

### 테스트 케이스 2: Planner Task (Multi-chain SINK)

**요청**: `planner` task의 T0 계산

**특수성**:
- Planner는 4개 chain의 SINK (Detection, SFM, Lane, LiDAR chain)
- 모든 chain이 6600ms hyperperiod을 사용
- 따라서 planner.hyperperiod = 6600ms

**검증**:
```
Task: planner
  offset: 0 us (ConfigMap에서 로드)
  period: 15 ms (ConfigMap에서 로드)
  hyperperiod: 6600 ms (ConfigMap에서 로드, 모든 chain 통합)

Expected T0: 다음 6600ms 경계 (offset=0이므로)
```

## 3. 다른 Hyperperiod 테스트

### Step 1: 테스트용 ConfigMap 적용

```bash
kubectl apply -f phase-offsets-test.yaml
```

### Step 2: 다양한 hyperperiod 검증

```yaml
# phase-offsets-test.yaml에서
task-a1.hyperperiod: "500"    # Chain A: 500ms
task-b1.hyperperiod: "500"    # Chain B: 500ms
sink.hyperperiod: "500"       # Sink uses max
```

**테스트**:
```bash
# Phase Daemon이 각 task의 hyperperiod을 올바르게 로드
# task-a1 → T0 기준: 500ms 경계
# task-b1 → T0 기준: 500ms 경계 (동일)
```

### Step 3: 서로 다른 Hyperperiod 테스트

```bash
kubectl apply -f phase-offsets-different-hyperperiods.yaml
```

**검증**:
```
task-a1.hyperperiod: "10000"  # Chain A: 10-second
task-b1.hyperperiod: "5000"   # Chain B: 5-second
sink.hyperperiod: "10000"     # Sink: max = 10000ms

expected:
- task-a1 T0: 10s 경계 기준
- task-b1 T0: 5s 경계 기준 (하지만 10s 경계에도 정렬)
- sink T0: 10s 경계 기준
```

## 4. Phase Daemon 구현 검증 체크리스트

### ConfigMap 로딩

- [ ] offset 엔트리 로드 (접미사 없음)
  ```go
  if !strings.HasSuffix(key, ".period") && !strings.HasSuffix(key, ".hyperperiod") {
      d.offsets[key] = parseIntValue(value)
  }
  ```

- [ ] period 엔트리 로드 (`.period` 접미사)
  ```go
  if strings.HasSuffix(key, ".period") {
      taskName := strings.TrimSuffix(key, ".period")
      d.periods[taskName] = parseIntValue(value)
  }
  ```

- [ ] hyperperiod 엔트리 로드 (`.hyperperiod` 접미사) **[NEW]**
  ```go
  if strings.HasSuffix(key, ".hyperperiod") {
      taskName := strings.TrimSuffix(key, ".hyperperiod")
      d.hyperperiods[taskName] = parseIntValue(value)  // ← 필수 추가
  }
  ```

### T0 계산

- [ ] Phase offset, period, hyperperiod을 모두 조회
  ```go
  phaseOffsetUs, _ := d.offsets[taskName]
  periodMs, _ := d.periods[taskName]
  hyperperiodMs, _ := d.hyperperiods[taskName]  // ← 필수 추가
  ```

- [ ] calculateActivationTime(phaseOffsetUs, periodMs, hyperperiodMs) 호출
  ```go
  tvSec, tvNsec := d.calculateActivationTime(
      phaseOffsetUs,   // int, microseconds
      periodMs,        // int, milliseconds
      hyperperiodMs,   // int, milliseconds [NEW]
  )
  ```

- [ ] 응답 전송
  ```go
  response := protocol.NewPhaseDaemonResponse(tvSec, tvNsec)
  ```

## 5. 통합 테스트 시나리오

### 시나리오 A: 정상적인 ConfigMap 로드

```yaml
apiVersion: v1
kind: ConfigMap
metadata:
  name: phase-offsets
data:
  task-x: "10000"
  task-x.period: "100"
  task-x.hyperperiod: "6600"
```

**테스트**:
```bash
# Phase Daemon 시작
kubectl apply -f phase-daemon-deployment.yaml

# 로그 확인
kubectl logs -f deployment/phase-daemon | grep "task-x"

# 예상
# [Phase Daemon] Task task-x: T0 = X.010000 (sec.nsec)
```

### 시나리오 B: ConfigMap 업데이트 감지

```bash
# 1. 초기 ConfigMap
kubectl apply -f phase-offsets-configmap.yaml

# 2. Phase offset 변경
kubectl patch configmap phase-offsets -p '{"data":{"detection":"50000"}}'

# 3. Daemon 로그에서 업데이트 감지 확인
kubectl logs -f deployment/phase-daemon

# 예상
# [Phase Daemon] ConfigMap modified, reloading...
# [Phase Daemon] Loaded 7 phase offsets and 7 task periods from ConfigMap
```

### 시나리오 C: 누락된 정보 처리

```bash
# 1. hyperperiod 없는 ConfigMap
cat <<EOF | kubectl apply -f -
apiVersion: v1
kind: ConfigMap
metadata:
  name: phase-offsets-incomplete
data:
  task-y: "20000"
  task-y.period: "100"
  # task-y.hyperperiod: 누락됨!
EOF

# 2. Task 요청
# Task: task-y
# Daemon 로그
# [Phase Daemon] Task task-y not found in hyperperiods
# [Phase Daemon] Returning error response

# 예상: error response (status = -1)
```

## 6. 디버깅 팁

### 로그 포맷 이해

```
[Phase Daemon] Loaded 7 phase offsets and 7 task periods from ConfigMap
```
- offset 엔트리 7개 로드됨
- period 엔트리 7개 로드됨

```
[Phase Daemon] Loaded 7 hyperperiods from ConfigMap
```
- hyperperiod 엔트리 7개 로드됨 ← **v2.0에서 추가**

```
[Phase Daemon] Task detection: offset=42000 us, period=200 ms, hyperperiod=6600 ms
[Phase Daemon] Calculated T0 = 1700000006.042000000 (sec.nsec)
```
- task "detection" 요청
- 계산에 사용된 값들 표시
- 계산 결과 T0 (절대 시간)

### 단위 확인

| 항목 | 단위 | 범위 | 예시 |
|------|------|------|------|
| phase offset | microseconds (us) | 0 ~ 9,999,999 | 42000 |
| period | milliseconds (ms) | 1 ~ 10000 | 200 |
| hyperperiod | milliseconds (ms) | 100 ~ 100000 | 6600 |
| T0 sec | seconds | Unix timestamp | 1700000006 |
| T0 nsec | nanoseconds | 0 ~ 999,999,999 | 42000000 |

### ConfigMap 검증 스크립트

```bash
#!/bin/bash

CONFIGMAP="phase-offsets"

echo "=== ConfigMap 데이터 검증 ==="

# Offset 개수
OFFSET_COUNT=$(kubectl get configmap $CONFIGMAP -o json | \
  jq '.data | keys[] | select(. | contains(".") | not) | length')
echo "Offset entries: $OFFSET_COUNT"

# Period 개수
PERIOD_COUNT=$(kubectl get configmap $CONFIGMAP -o json | \
  jq '.data | keys[] | select(. | contains(".period")) | length')
echo "Period entries: $PERIOD_COUNT"

# Hyperperiod 개수
HYPERPERIOD_COUNT=$(kubectl get configmap $CONFIGMAP -o json | \
  jq '.data | keys[] | select(. | contains(".hyperperiod")) | length')
echo "Hyperperiod entries: $HYPERPERIOD_COUNT"

# 불완전한 엔트리 확인
echo ""
echo "=== 불완전한 엔트리 확인 ==="
kubectl get configmap $CONFIGMAP -o json | jq '.data | keys[]' | while read task; do
  task=$(echo $task | tr -d '"')
  if [[ ! $task == *"."* ]]; then
    period="${task}.period"
    hyperperiod="${task}.hyperperiod"
    has_period=$(kubectl get configmap $CONFIGMAP -o json | jq ".data[\"$period\"]")
    has_hyperperiod=$(kubectl get configmap $CONFIGMAP -o json | jq ".data[\"$hyperperiod\"]")

    if [[ "$has_period" == "null" || "$has_hyperperiod" == "null" ]]; then
      echo "⚠️  Task '$task' missing: period=$has_period, hyperperiod=$has_hyperperiod"
    else
      echo "✅ Task '$task' complete"
    fi
  fi
done
```

## 7. 예상 결과 요약

### v2.0 변경사항 (Hyperperiod 추가)

**Phase Daemon 초기화**:
```
Before: 2개 맵 로드 (offsets, periods)
After:  3개 맵 로드 (offsets, periods, hyperperiods) ← NEW
```

**T0 계산 함수**:
```go
Before: calculateActivationTime() 하드코딩된 hyperperiodMs=6600

After:  calculateActivationTime(phaseOffsetUs, periodMs, hyperperiodMs)
        → hyperperiodMs은 파라미터로 전달
```

**검증 기준**:
- [ ] ConfigMap에서 `.hyperperiod` 엔트리 로드
- [ ] 각 task마다 정확한 hyperperiod 값 조회
- [ ] T0 계산에 task별 hyperperiod 사용
- [ ] 다른 hyperperiod 값을 가진 chain들도 올바르게 동작

