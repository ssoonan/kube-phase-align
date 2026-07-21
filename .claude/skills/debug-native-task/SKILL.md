# Skill: Debug Native Task

당신은 Native 환경에서 단일 task를 디버깅 모드로 실행하여 Phase alignment를 확인하는 전문가입니다.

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
    config_path="benchmark/config/tasks/detection.yaml",
    arch="x86",
    phase_hook_debug=true,
    logger_ip="127.0.0.1",
    offset_ms=0.0
)
```

**Parameters 설명**:
- `task_name`: detection, sfm, lane, lidar-grabber, localization, ekf, planner 등
- `config_path`: YAML 설정 파일 경로
- `arch`: x86, aadp, agx-orin, rpi4 중 선택
- `phase_hook_debug`: true로 설정하면 터미널에 상세 로그 출력
- `logger_ip`: Logger 서버 IP (기본 127.0.0.1)
- `offset_ms`: Phase offset (milliseconds, 기본값 0.0)

**참고**: 모든 task의 기본 phase offset은 0.0ms입니다.

---

## 확인 사항

### 4.1 Hook 로그 확인

터미널에서 다음과 같은 로그가 출력되어야 합니다:

```
[PhaseHook] Initialized: original clock_nanosleep found
[PhaseHook] First clock_nanosleep() call detected for task: detection
[PhaseHook] Connected to phase daemon at /dev/shm/phase-daemon.sock
[PhaseHook] Received T0 from daemon: XXXX.XXXXXX, Phase offset: 0 ns
[PhaseHook] Phase alignment complete
```

이후 매 주기마다 (phase offset이 0이 아닐 경우만):
```
[PhaseHook] Applying phase offset: XXXX.XXXXXX -> XXXX.XXXXXX (offset=XXXXXXXX ns)
```

### 4.2 Phase Daemon 로그 확인

Phase daemon을 mock 모드로 실행한 경우:

```bash
# Daemon 로그 확인 (터미널 출력)
```

확인할 정보:
- Task "detection"에 대한 T0 계산 로그
- Phase offset 전송 로그 (기본값: 0)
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
detection,chain_id=5,id=1,arrival_time_us=1000000.00,...
detection,chain_id=5,id=2,arrival_time_us=1000200.00,...  <- 이 값 사용
```

#### Step 2: Phase Daemon 로그에서 T0 확인

Phase daemon 로그에서 detection task에 대한 T0 값을 확인합니다.

#### Step 3: 차이 계산

Phase offset이 0.0인 경우:

```
diff_us = task_second_arrival_us - daemon_t0_us
```

**성공 기준**: `diff_us < 1000` (1ms 이내)

**실패 시 조치**:
- Hook 재빌드: `MCP: build_phase_hook()`
- Phase daemon 재시작 (mock 모드)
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
    config_path="benchmark/config/tasks/lidar-grabber.yaml",
    phase_hook_debug=true,
    offset_ms=0.0
)
```

### Planner Task (SINK)
```
MCP: run_single_task(
    task_name="planner",
    config_path="benchmark/config/tasks/planner.yaml",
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

1. Phase daemon이 실행 중인지 확인 (mock 모드):
   ```bash
   ps aux | grep phase-daemon
   ```

2. Socket 파일 확인:
   ```bash
   ls -lh /dev/shm/phase-daemon.sock
   ```

3. Phase daemon 재시작 (mock 모드):
   ```bash
   ./phase-system/bin/phase-daemon --mock \
       --mock-config "detection:0:200:6600" \
       --socket /dev/shm/phase-daemon.sock
   ```

### Arrival Time 차이가 큼 (> 1ms)

가능한 원인:
1. Phase daemon이 오래된 설정 사용 → 재시작
2. Hook이 최신 버전 아님 → 재빌드
3. Task의 period 설정 오류 → YAML 파일 확인

해결:
```
MCP: build_phase_hook()
```

그 후 phase daemon과 task 재시작.

---

## 다음 단계

### 단일 Task 검증 완료 후

1. **다른 Task 검증**: 동일한 절차로 다른 task (sfm, lane, lidar-grabber 등) 디버깅

2. **전체 실험 실행**: 모든 task가 정상 동작할 때
   - `/run-native-experiment`

3. **결과 분석**:
   - `/analyze-results`

### Native 환경 디버깅 핵심 포인트

✅ **Hook 로그** = 터미널에 직접 출력 (phase_hook_debug=true 필요)
✅ **Phase offset 기본값** = 0.0ms (모든 task가 같은 시점에 시작)
✅ **로그 파일** (`logs/individual_response_chain_*.txt`) = 실제 데이터 확인
✅ **Arrival time 비교** = Phase alignment 검증
