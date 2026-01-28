# Skill: Debug K8s Task

당신은 Kubernetes 환경에서 단일 task를 디버깅하여 Phase alignment를 확인하는 전문가입니다.

## Skill Parameters

이 skill은 다음 parameter를 받을 수 있습니다:

- `task_id=<N>`: 분석할 task_id 지정 (0 또는 1)
  - 지정하지 않으면: PHASE_HOOK_MODE에 따라 자동 선택
  - `PHASE_HOOK_MODE: "oci-hook"` → task_id=0 사용
  - `PHASE_HOOK_MODE: "ld-preload"` → task_id=1 사용

**사용 예시**:
```
/debug-k8s-task task_id=0     # 첫 번째 task부터 분석
/debug-k8s-task task_id=1     # 두 번째 task부터 분석
/debug-k8s-task               # 자동 선택 (ConfigMap 확인)
```

## 실행 순서

### 0. 사전 준비

`./.claude/skills/build-phase-system/SKILL.md`  내용에 따라 Phase System에 변경이 있다면 새로 빌드 한 이후 새로운 image라 K8s에 배포된 상태여야 합니다. 해당 내용은 해당 skill을 참고하세요

### 1. Logger Pod 재시작 (Volume 연결 초기화)

NRI plugin 및 Phase daemon이 정상 작동한다는 가정하에 다음 스텝을 진행합니다.

Detection pod를 배포하기 전에 먼저 logger pod를 재시작하여 volume 연결을 초기화합니다.

```bash
# Logger pod 삭제 (Deployment로 자동 재생성됨)
kubectl delete pod -n rtacc -l app=logger

# 재생성 대기 및 확인 (5초)
sleep 5 && kubectl get pods -n rtacc -l app=logger
```

**예상 출력**:
```
NAME                      READY   STATUS    RESTARTS   AGE
logger-55cdff4bc4-xxxxx   1/1     Running   0          3s
```

**이유**: Logger pod를 재시작하면 PVC가 깔끔하게 재마운트되어 로그 파일 생성 문제를 사전에 방지할 수 있습니다.

---

### 2. Detection Pod 배포

```bash
kubectl apply -f deployment/k8s/20-detection-deployment.yaml
```

**확인**:
```bash
kubectl get pods -n rtacc -l app=detection
```

**예상 출력**:
```
NAME                         READY   STATUS    RESTARTS   AGE
detection-xxxxxxxxxx-xxxxx   1/1     Running   0          10s
```

---

### 3. Phase Daemon 로그 확인

먼저 Phase daemon의 pod 이름을 확인합니다:

```bash
kubectl get pods -n rtacc -l app=phase-daemon
```

**예상 출력**:
```
NAME                            READY   STATUS    RESTARTS   AGE
phase-daemon-xxxxxxxxxx-xxxxx   1/1     Running   0          5m
```

Phase daemon 로그에서 detection에 대한 T0 계산 확인:

```bash
kubectl logs -n rtacc phase-daemon-xxxxxxxxxx-xxxxx --tail=50
```

**확인할 정보**:
```
[PhaseHook] Task: detection, Period: 200ms, Hyperperiod: 6600ms
[PhaseHook] Calculated T0: XXXX.XXXXXX (sec.nsec)
[PhaseHook] Phase offset: 0 us
[PhaseHook] Sent T0 to task detection
```

T0 값을 microseconds로 변환합니다:
```
T0_us = T0_sec * 1,000,000 + T0_nsec / 1,000
```

---

### 4. Phase Hook Mode 확인

먼저 현재 Phase Hook 모드를 확인합니다:

```bash
kubectl get configmap nri-phase-hook-config -n rtacc -o jsonpath='{.data.PHASE_HOOK_MODE}'
```

**예상 출력**:
- `oci-hook`: OCI Hook 모드 (첫 번째 task부터 phase aligned)
- `ld-preload`: LD_PRELOAD 모드 (두 번째 task부터 phase aligned)

**분석할 task_id 결정**:
- **OCI Hook 모드**: task_id=0부터 분석 (첫 번째 task가 phase aligned)
- **LD_PRELOAD 모드**: task_id=1부터 분석 (첫 번째 task는 alignment 전)
- **Skill parameter 지정**: `task_id=<N>` 인자로 명시적 지정 가능

---

### 5. Task 로그 확인

**중요**: K8s 환경에서 task-runner는 **Console 로그를 출력하지 않습니다**.
- `kubectl logs <pod-name>` 으로 확인해도 아무것도 나오지 않음 (정상)
- 대신 모든 로그는 **volume 기반 로그 파일**에 저장됨

Detection task의 로그 파일을 확인합니다:

```bash
cat logs/k8s/individual_task_detection.csv
```

또는:
```
Read: logs/k8s/individual_task_detection.csv
```

**분석할 줄 선택** (Phase Hook Mode 또는 skill parameter에 따라):

**OCI Hook 모드 또는 task_id=0 지정**:
- **첫 번째 줄** (task_id=0)의 arrival_time_us를 확인
- OCI Hook은 첫 실행부터 phase alignment 적용

**LD_PRELOAD 모드 또는 task_id=1 지정**:
- **두 번째 줄** (task_id=1)의 arrival_time_us를 확인
- LD_PRELOAD는 첫 번째 호출에서 alignment 수행, 두 번째부터 적용

**예상 포맷**:
```csv
task_name,chain_id,task_id,arrival_time_us,completion_time_us,response_time_us
detection,5,0,1000000.00,1000145.23,145.23  <- OCI Hook: 이 줄 사용
detection,5,1,1000200.00,1000345.67,145.67  <- LD_PRELOAD: 이 줄 사용
detection,5,2,1000400.00,1000545.89,145.89
```

해당 줄의 `arrival_time_us` 값을 기록합니다.

---

### 6. Arrival Time 비교

#### Step 1: 값 추출

- **Phase Daemon T0**: 위에서 계산한 `T0_us` (예: 1000000.000)
- **Task Arrival Time**: 선택한 줄(task_id=0 또는 1)의 `arrival_time_us` (예: 1000000.123)

#### Step 2: 차이 계산

Phase offset이 0.0인 경우:

```
diff_us = task_arrival_time_us - daemon_T0_us
```

**예시**:
```
diff_us = 1000000.123 - 1000000.000 = 0.123 us
```

#### Step 3: 성공 기준

**검증 로직**:
```
if abs(diff_us) < 1000:  # 1ms 이내
    print("✓ Phase alignment 성공!")
else:
    print("✗ Phase alignment 실패")
```

**성공 예시**:
```
T0: 1000000.000 us
Phase offset: 0 us
Expected arrival: 1000000.000 us (또는 1000000 + N*200000)
Actual arrival: 1000000.123 us
Diff: 0.123 us < 1000 us → ✓ 성공
```

**참고**: Phase offset이 0.0이므로 T0와 arrival_time이 거의 일치해야 합니다 (주기의 배수 차이는 허용).

---

### 7. 로그 파일이 생성되지 않는 경우

#### 문제 증상

Detection pod를 배포했지만 `logs/k8s/individual_task_detection.csv` 파일이 생성되지 않음.

#### 원인

Logger pod의 볼륨 마운트 이슈 (PVC binding 문제 또는 권한 문제) 또는 Logger pod이 실행되지 않음.

#### 해결 방법

**Step 1: Logger pod이 실행 중인지 확인**

```bash
kubectl get pods -n rtacc -l app=logger-server
```

**예상 출력**:
```
NAME                             READY   STATUS    RESTARTS   AGE
logger-server-xxxxxxxxxx-xxxxx   1/1     Running   0          5m
```

Logger pod이 없거나 CrashLoopBackOff 상태면 재배포 필요.

**Step 2: Logger pod 삭제 및 재생성**

```bash
# 기존 pod 삭제
kubectl delete pod -n rtacc -l app=logger-server

# 재확인
kubectl get pods -n rtacc -l app=logger-server
```

**Step 3: 볼륨 마운트 확인**

```bash
kubectl describe pod -n rtacc -l app=logger-server | grep -A 5 Volumes
```

**확인 사항**:
- PVC `rtacc-logs-pvc`가 마운트되었는지
- Mount path가 `/app/logs`인지

**Step 4: Detection pod 재생성**

```bash
# 기존 pod 삭제
kubectl delete pod -n rtacc -l app=detection

# 재배포
kubectl apply -f deployment/k8s/20-detection-deployment.yaml
```

**Step 5: 로그 파일 생성 확인**

5초 대기 후:

```bash
ls -lh logs/k8s/individual_task_detection.csv
```

**예상 출력**:
```
-rw-r--r-- 1 rtos-ubuntu rtos-ubuntu 2.5K Jan 14 12:34 logs/k8s/individual_task_detection.csv
```

**Step 6: 파일이 계속 생성되지 않으면**

Logger pod의 로그 확인:
```bash
kubectl logs -n rtacc -l app=logger-server --tail=50
```

Task pod의 상태 확인:
```bash
kubectl describe pod -n rtacc -l app=detection
```

---

### 8. K8s 환경 추가 디버깅

#### 8.1 Detection Pod Console 로그 확인

```bash
kubectl logs -n rtacc -l app=detection --tail=100
```

**주의**: K8s 환경에서는 **task-runner가 console 로그를 출력하지 않습니다** (정상).
- 위 명령으로 아무것도 나오지 않으면 정상 동작
- 모든 로그는 volume 기반 파일로 저장됨 (`logs/k8s/individual_task_detection.csv`)

**Pod가 정상 실행 중인지 확인하려면**:
```bash
kubectl get pods -n rtacc -l app=detection -o wide
```

**예상 출력**:
```
NAME                         READY   STATUS    RESTARTS   AGE
detection-5d45f79d75-jbl8v   1/1     Running   0          2m
```

#### 8.2 Phase Daemon 로그 모니터링 (실시간)

```bash
# Phase daemon 로그 (실시간)
kubectl logs -n rtacc -l app=phase-daemon -f
```

**확인 사항**:
- `Received request for task: detection` 메시지
- `T0 = ...` 값 확인
- Phase offset 전송 확인 (0 us)

**참고**: Detection pod의 console 로그는 없지만, Phase daemon 로그로 통신 여부 확인 가능

#### 8.3 ConfigMap 확인

Phase offset 설정이 올바른지 확인:

```bash
kubectl get configmap phase-offsets -n rtacc -o yaml
```

**확인 내용** (기본값: 모든 phase offset = 0):
```yaml
data:
  detection.phase: "0"          # microseconds (기본값)
  detection.period: "200"       # milliseconds
  detection.hyperperiod: "6600" # milliseconds
```

**수정이 필요하면**:
```bash
kubectl edit configmap phase-offsets -n rtacc
```

수정 후 Phase daemon 재시작:
```bash
kubectl rollout restart deployment phase-daemon -n rtacc
```

---

### 9. K8s 환경 문제 해결

#### Pod이 CrashLoopBackOff

**확인**:
```bash
kubectl describe pod -n rtacc -l app=detection
```

**가능한 원인**:
1. Image pull 실패 → Docker 이미지 재빌드 필요
2. ConfigMap 없음 → K8s 인프라 재배포
3. Phase daemon 연결 실패 → Phase daemon 로그 확인

#### Logger에 로그가 전송되지 않음

**확인**:
```bash
# Logger pod가 실행 중인지
kubectl get pods -n rtacc -l app=logger-server

# Logger UDP 포트 확인
kubectl get svc -n rtacc logger-server
```

**예상 출력**:
```
NAME            TYPE        CLUSTER-IP      EXTERNAL-IP   PORT(S)    AGE
logger-server   ClusterIP   10.43.xxx.xxx   <none>        9999/UDP   10m
```

#### Phase Daemon이 T0를 계산하지 않음

**확인**:
```bash
kubectl logs -n rtacc -l app=phase-daemon --tail=100 | grep detection
```

**아무 로그도 없으면**:
1. Detection pod가 phase daemon에 쿼리를 보내지 않음 → Hook 문제
2. UDS socket 경로 문제 → Phase daemon 로그 확인

**해결**:
- Docker 이미지에 hook이 포함되었는지 확인
- NRI plugin 설치 여부 확인

---

## 다른 Task 디버깅

동일한 방법으로 다른 task도 디버깅할 수 있습니다:

### LiDAR Task
```bash
kubectl apply -f deployment/k8s/01-lidar-grabber-deployment.yaml
# logs/k8s/individual_task_lidar-grabber.csv 확인
```

### Planner Task (SINK)
```bash
kubectl apply -f deployment/k8s/06-planner-deployment.yaml
# logs/k8s/individual_task_planner.csv 확인
```

---

## 다음 단계

### 단일 Task 검증 완료 후

1. **다른 Task 검증**: 동일한 절차로 다른 task (sfm, lane, lidar-grabber 등) 디버깅

2. **전체 실험 실행**: 모든 chain이 정상 동작할 때
   - `/run-k8s-experiment`

3. **결과 분석**:
   - `/analyze-results`

4. **환경 정리**:
   - `/cleanup-all`

---

## K8s 환경 디버깅 핵심 포인트

✅ **Console 로그 없음** = 정상 (모든 로그는 volume 파일에 저장)
✅ **Phase daemon 로그** = 통신 여부 확인
✅ **로그 파일** (`logs/k8s/individual_task_*.csv`) = 실제 데이터 확인
✅ **Phase offset 기본값** = 0 us (모든 task가 같은 시점에 시작)
✅ **Arrival time 비교** = Phase alignment 검증 (T0 ≈ arrival_time)
