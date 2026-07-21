# Skill: Run Native Experiment

당신은 Native 환경에서 전체 task chain 실험을 실행하는 전문가입니다.

## 실행 순서

### 1. 로그 정리

이전 실험의 로그를 정리합니다.

```
MCP: cleanup_logs(targets=["local", "shm"])
```

### 2. 실시간 시스템 재설정

CPU 주파수 및 RT scheduler를 재설정합니다.

```
MCP: setup_realtime_system(arch="x86")
```

### 3. Logger 서버 시작

```
MCP: start_logger_server(background=true)
```

### 4. 모든 Task 실행

```
MCP: run_all_tasks(
    arch="x86",
    duration=60,
    debug=false,
    pinning=true
)
```

**Parameters**:
- `arch`: 아키텍처 (x86, aadp, agx-orin, rpi4)
- `duration`: 실행 시간 (초). `null`이면 무제한
- `debug`: Debug 모드 (false = Production, true = Debug)
- `pinning`: CPU core pinning 활성화 (true 권장)

**실행되는 Tasks**:
1. lidar-grabber (Chain 1)
2. detection (Chain 5)
3. sfm (Chain 3)
4. lane (Chain 4)
5. localization (Chain 1)
6. ekf (Chain 1)
7. planner (SINK)
8. canbus-polling
9. dasm

---

## 실시간 모니터링 (Optional)

### 5.1 E2E Latency 모니터링

```bash
tail -f logs/e2e_response_chain_*.txt
```

**출력 예시**:
```
planner,chain_id=1,chain_type=FULL,producer_task_id=3,planner_task_id=68,arrival_time_us=1000123.45,end_time_us=1000278.90,e2e_response_time_us=155.45
planner,chain_id=5,chain_type=FULL,producer_task_id=1,planner_task_id=68,arrival_time_us=1000123.45,end_time_us=1000278.90,e2e_response_time_us=155.45
```

### 5.2 Individual Task Response Time

```bash
tail -f logs/individual_response_chain_*.txt
```

### 5.3 SHM 상태 확인

```bash
ls -lh /dev/shm/rtacc/*
```

**예상 파일**:
- `/dev/shm/rtacc/detection` (750KB)
- `/dev/shm/rtacc/lidar-grabber` (1500KB)
- `/dev/shm/rtacc/sfm` (24KB)
- `/dev/shm/rtacc/lane` (256B)
- 등등...

### 5.4 프로세스 상태 확인

```bash
ps aux | grep task-runner
```

---

## 결과 분석

### 6. 실험 종료 후 분석

실험이 완료되면 Python 분석 스크립트를 실행합니다.

```bash
python experiments/analysis/run_analysis.py logs/
```

**생성되는 파일**:
- `logs/statistics.csv`: Chain별 통계 요약
- `logs/plots/*.png`: 히스토그램 및 시계열 플롯
  - E2E response time 히스토그램 (Chain별)
  - Individual task response time 분포
  - 시계열 플롯

### 6.1 통계 CSV 확인

```
Read: logs/statistics.csv
```

**포함 내용**:
- Chain ID
- Mean, Median, Std Dev
- Min, Max
- Percentiles (50, 95, 99, 99.9)

### 6.2 플롯 확인

생성된 플롯 파일 목록:
```bash
ls -lh logs/plots/
```

---

## 실험 중단

### 모든 Task 강제 종료

```
MCP: force_kill_processes(pattern="task-runner|logger-server")
```

### Logger 서버만 종료

```
MCP: force_kill_processes(pattern="logger-server")
```

---

## 문제 해결

### Task가 시작되지 않음

#### 원인 1: 바이너리가 없음
```
MCP: build_task_runner(build_type="Production")
```

#### 원인 2: Hook 라이브러리가 없음
```
MCP: build_phase_hook()
```

#### 원인 3: 실시간 설정 미적용
```
MCP: setup_realtime_system(arch="x86")
```

### Deadline Miss 발생

**로그 확인**:
```bash
grep "deadline" logs/individual_response_chain_*.txt
```

**해결 방법**:
1. CPU 주파수가 고정되었는지 확인:
   ```bash
   cat /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor
   ```
   모두 `userspace` 또는 `performance`여야 함

2. 다른 프로세스가 CPU를 사용하는지 확인:
   ```bash
   top
   ```

3. RT scheduler 설정 확인:
   ```bash
   cat /proc/sys/kernel/sched_rt_runtime_us
   ```
   `-1`이어야 함

### SHM 파일 Permission Denied

```
MCP: cleanup_logs(targets=["shm"])
```

그 후 재시작:
```
MCP: run_all_tasks(arch="x86", duration=60, pinning=true)
```

---

## 장기 실험

무제한 시간 실행:

```
MCP: run_all_tasks(arch="x86", duration=null, pinning=true)
```

종료는 수동으로:
```
MCP: force_kill_processes(pattern="task-runner|logger-server")
```

---

## 다음 단계

- 로그 분석: `/analyze-results`
- 정리 작업: `/cleanup-all`
- K8s 실험: `/run-k8s-experiment`
