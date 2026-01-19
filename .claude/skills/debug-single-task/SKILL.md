# Skill: Debug Single Task

당신은 단일 task를 디버깅 모드로 실행하여 Phase alignment를 확인하는 전문가입니다.

## 실행 순서

### 1. Debug 빌드

터미널에 로그를 출력하는 Debug 모드로 빌드합니다.

```
MCP: build_task_runner(build_type="Debug")
```

### 2. Logger 서버 시작

```
MCP: start_logger_server(background=true)
```

### 3. Task 실행 (Phase Hook Debug 활성화)

Detection task를 예시로 실행합니다:

```
MCP: run_single_task(
    task_name="detection",
    config_path="config/tasks/detection.yaml",
    arch="x86",
    phase_hook_debug=true,
    logger_ip="127.0.0.1",
    offset_ms=42.0
)
```

**Parameters 설명**:
- `task_name`: detection, sfm, lane, lidar-grabber, localization, ekf, planner 등
- `config_path`: YAML 설정 파일 경로
- `arch`: x86, aadp, agx-orin, rpi4 중 선택
- `phase_hook_debug`: true로 설정하면 터미널에 상세 로그 출력
- `logger_ip`: Logger 서버 IP (기본 127.0.0.1)
- `offset_ms`: Phase offset (milliseconds)

**Phase Offset 예시** (Chain 별):
- Detection (Chain 5): 42.0ms
- LiDAR (Chain 1): 35.0ms
- Localization (Chain 1): 28.0ms
- EKF (Chain 1): 20.0ms
- SFM (Chain 3): 15.0ms
- Lane (Chain 4): 10.0ms
- Planner (SINK): 0.0ms

---

## 확인 사항

### 4.1 Hook 로그 확인

터미널에서 다음과 같은 로그가 출력되어야 합니다:

```
[PhaseHook] Initialized: original clock_nanosleep found
[PhaseHook] First clock_nanosleep() call detected for task: detection
[PhaseHook] Connected to phase daemon at /dev/shm/phase-daemon.sock
[PhaseHook] Received T0 from daemon: XXXX.XXXXXX, Phase offset: XXXXXXXX ns
[PhaseHook] Phase alignment complete
```

이후 매 주기마다:
```
[PhaseHook] Applying phase offset: XXXX.XXXXXX -> XXXX.XXXXXX (offset=XXXXXXXX ns)
```

### 4.2 Phase Daemon 로그 확인

```bash
kubectl logs -n rtacc -l app=phase-daemon --tail=50
```

확인할 정보:
- Task "detection"에 대한 T0 계산 로그
- Phase offset 전송 로그
- Request/Response 통신 성공 여부

### 4.3 Arrival Time 비교

#### Step 1: Task의 로그 파일 읽기

```
Read: logs/individual_response_chain_5.txt
```

Detection task의 **두 번째** arrival_time_us를 찾습니다.
(첫 번째는 phase align 전이므로 두 번째부터 확인)

예시 로그:
```
detection,chain_id=5,id=1,arrival_time_us=1000123.45,...
detection,chain_id=5,id=2,arrival_time_us=1000323.45,...  <- 이 값 사용
```

#### Step 2: Phase Daemon 로그에서 T0 확인

Phase daemon 로그에서 detection task에 대한 T0 값을 확인합니다.

#### Step 3: 차이 계산

```
diff_us = task_second_arrival_us - daemon_t0_us
```

**성공 기준**: `diff_us < 1000` (1ms 이내)

**실패 시 조치**:
- Hook 재빌드: `MCP: build_phase_hook()`
- Phase daemon 재배포: `MCP: deploy_phase_daemon()`
- Task 재시작

---

## Task 종료

### 5. Task 프로세스 종료

위 단계에서 받은 PID로 종료합니다:

```
MCP: stop_task(pid=<PID>, force=false)
```

강제 종료가 필요하면:
```
MCP: stop_task(pid=<PID>, force=true)
```

---

## 다른 Task 디버깅

동일한 방법으로 다른 task도 디버깅할 수 있습니다:

### LiDAR Task
```
MCP: run_single_task(
    task_name="lidar-grabber",
    config_path="config/tasks/lidar-grabber.yaml",
    phase_hook_debug=true,
    offset_ms=35.0
)
```

### Planner Task (SINK)
```
MCP: run_single_task(
    task_name="planner",
    config_path="config/tasks/planner.yaml",
    phase_hook_debug=true,
    offset_ms=0.0
)
```

---

## 문제 해결

### Hook 로그가 출력되지 않음

1. PHASE_HOOK_DEBUG=1이 설정되었는지 확인 (MCP에서 `phase_hook_debug=true`)
2. LD_PRELOAD 경로 확인:
   ```bash
   ls -lh phase-system/hooks/libphase_hook.so
   ```

### Phase Daemon 연결 실패

1. Phase daemon이 실행 중인지 확인:
   ```bash
   kubectl get pods -n rtacc -l app=phase-daemon
   ```

2. Socket 파일 확인:
   ```bash
   ls -lh /dev/shm/phase-daemon.sock
   ```

3. Phase daemon 재배포:
   ```
   MCP: deploy_phase_daemon()
   ```

### Arrival Time 차이가 큼 (> 1ms)

가능한 원인:
1. Phase daemon이 오래된 설정 사용 → 재배포
2. Hook이 최신 버전 아님 → 재빌드
3. Task의 period 설정 오류 → YAML 파일 확인

해결:
```
MCP: build_phase_hook()
MCP: deploy_phase_daemon()
```

그 후 task 재시작.

---

## K8s 환경에서 디버깅

K8s 환경에서는 MCP를 사용하지 않고 직접 kubectl로 디버깅합니다.

### 1. Detection Pod 배포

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

### 2. Phase Daemon 로그 확인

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
[PhaseHook] Phase offset: 42000 us
[PhaseHook] Sent T0 to task detection
```

T0 값을 microseconds로 변환합니다:
```
T0_us = T0_sec * 1,000,000 + T0_nsec / 1,000
```

---

### 3. Task 로그 확인 (K8s 환경에서는 Console 로그 없음)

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

**중요**: **두 번째 줄** (task_id=1)의 arrival_time_us를 확인합니다.
(첫 번째 줄은 phase alignment 전이므로 무시)

**예상 포맷**:
```csv
task_name,chain_id,task_id,arrival_time_us,completion_time_us,response_time_us
detection,5,0,1000000.00,1000145.23,145.23
detection,5,1,1000200.00,1000345.67,145.67  <- 이 arrival_time_us 사용
detection,5,2,1000400.00,1000545.89,145.89
```

두 번째 줄의 `arrival_time_us` 값을 기록합니다.

---

### 4. Arrival Time 비교

#### Step 1: 값 추출

- **Phase Daemon T0**: 위에서 계산한 `T0_us` (예: 1000042.000)
- **Task Arrival Time**: 두 번째 줄의 `arrival_time_us` (예: 1000200.000)

#### Step 2: 차이 계산

```
diff_us = task_arrival_time_us - daemon_T0_us
```

**예시**:
```
diff_us = 1000200.000 - 1000042.000 = 158.000 us
```

#### Step 3: 성공 기준

**Phase offset 고려한 차이 확인**:
- Detection의 phase offset: 42000 us (42 ms)
- Period: 200000 us (200 ms)

**검증 로직**:
```
expected_offset = phase_offset_us
actual_offset = (task_arrival_time_us - daemon_T0_us) % period_us

if abs(actual_offset - expected_offset) < 1000:  # 1ms 이내
    print("✓ Phase alignment 성공!")
else:
    print("✗ Phase alignment 실패")
```

**성공 예시**:
```
T0: 1000000.000 us
Phase offset: 42000 us
Expected arrival: 1000042.000 us (또는 1000042 + N*200000)
Actual arrival: 1000042.123 us
Diff: 0.123 us < 1000 us → ✓ 성공
```

---

### 5. 로그 파일이 생성되지 않는 경우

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

30초 대기 후:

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

### 6. K8s 환경 추가 디버깅

#### 6.1 Detection Pod Console 로그 확인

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

#### 6.2 Phase Daemon 로그 모니터링 (실시간)

```bash
# Phase daemon 로그 (실시간)
kubectl logs -n rtacc -l app=phase-daemon -f
```

**확인 사항**:
- `Received request for task: detection` 메시지
- `T0 = ...` 값 확인
- Phase offset 전송 확인

**참고**: Detection pod의 console 로그는 없지만, Phase daemon 로그로 통신 여부 확인 가능

#### 6.3 ConfigMap 확인

Phase offset 설정이 올바른지 확인:

```bash
kubectl get configmap phase-offsets -n rtacc -o yaml
```

**확인 내용**:
```yaml
data:
  detection.phase: "42000"      # microseconds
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

### 7. K8s 환경 문제 해결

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

## K8s vs Native 비교

| 측면 | Native 환경 | K8s 환경 |
|------|------------|----------|
| **실행 방법** | MCP: run_single_task() | kubectl apply -f *.yaml |
| **로그 위치** | logs/individual_response_chain_*.txt | logs/k8s/individual_task_*.csv |
| **Hook 로그** | 터미널 직접 출력 | kubectl logs로 확인 |
| **Phase Daemon** | /dev/shm/phase-daemon.sock | K8s Service 통해 연결 |
| **디버깅 난이도** | 쉬움 (직접 제어) | 중간 (Pod lifecycle 이해 필요) |

---

## 다음 단계

### 단일 Task 검증 완료 후

1. **다른 Task 검증**: 동일한 절차로 다른 task (sfm, lane, lidar-grabber 등) 디버깅
   ```bash
   kubectl apply -f deployment/k8s/01-lidar-grabber-deployment.yaml
   # logs/k8s/individual_task_lidar-grabber.csv 확인
   ```

2. **전체 실험 실행**: 모든 chain이 정상 동작할 때
   - `/run-k8s-experiment` (K8s environment)
   - `/run-native-experiment` (Native environment)

3. **결과 분석**:
   - `/analyze-results` (Log analysis and visualization)

4. **환경 정리**:
   - `/cleanup-all` (Remove all pods and data)

### K8s 환경 디버깅 핵심 포인트

✅ **Console 로그 없음** = 정상 (모든 로그는 volume 파일에 저장)
✅ **Phase daemon 로그** = 통신 여부 확인
✅ **로그 파일** (`logs/k8s/individual_task_*.csv`) = 실제 데이터 확인
✅ **Arrival time 비교** = Phase alignment 검증
