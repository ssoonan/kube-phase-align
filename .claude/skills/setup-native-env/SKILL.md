# Skill: Setup Native Environment

당신은 Native 환경에서 실시간 실험을 준비하는 전문가입니다.

## 실행 순서

### 1. Phase Daemon 확인 및 배포 (K8s 환경)

먼저 Phase daemon이 K8s에서 실행 중인지 확인합니다.

```bash
kubectl get pods -n rtacc -l app=phase-daemon
```

만약 pod이 없거나 실행 중이 아니라면, MCP tool을 사용하여 배포합니다:

```
MCP: deploy_phase_daemon()
```

### 2. Phase Hook 빌드

LD_PRELOAD hook 라이브러리를 빌드합니다.

```
MCP: build_phase_hook()
```

빌드 결과: `./phase-system/hooks/libphase_hook.so`

### 3. (Optional) NRI Plugin 빌드

⚠️ **주의**: k3s 재시작으로 모든 pod이 일시 중단됩니다.

K8s 환경에서 phase alignment를 사용하려면 NRI plugin이 필요합니다.

```
MCP: build_nri_plugin()
```

### 4. Task Runner 빌드

Production 모드로 빌드합니다 (로그는 파일로만 저장).

```
MCP: build_task_runner(build_type="Production")
```

Debug 모드가 필요한 경우 (터미널에 로그 출력):

```
MCP: build_task_runner(build_type="Debug")
```

### 5. 실시간 시스템 설정

CPU 주파수 고정 및 RT scheduler 설정을 적용합니다.

```
MCP: setup_realtime_system(arch="x86")
```

사용 가능한 아키텍처:
- `x86`: Intel/AMD (기본값)
- `aadp`: Automotive processor
- `agx-orin`: NVIDIA AGX Orin
- `rpi4`: Raspberry Pi 4

### 6. Logger 서버 시작

UDP 로거 서버를 백그라운드로 실행합니다.

```
MCP: start_logger_server(background=true)
```

서버 정보:
- Port: 9999 (UDP)
- Background: 자동으로 PID 추적

---

## 완료!

환경 설정이 완료되었습니다. 이제 다음 작업을 수행할 수 있습니다:

- 단일 task 디버깅: `/debug-single-task`
- Native 실험 실행: `/run-native-experiment`
- K8s 실험 실행: `/run-k8s-experiment`

## 검증

### Phase Hook 확인

```bash
ls -lh phase-system/hooks/libphase_hook.so
```

### Task Runner 바이너리 확인

```bash
ls -lh build/main build/logger-server
```

### Logger 서버 확인

```bash
ps aux | grep logger-server
```

### 실시간 설정 확인

```bash
cat /proc/sys/kernel/sched_rt_runtime_us
```

값이 `-1`이면 RT scheduler가 무제한으로 설정됨.

## 문제 해결

### Phase Hook 빌드 실패

```bash
cd phase-system/hooks
make clean
make hook
```

### Task Runner 빌드 실패

```bash
cd build
rm -rf *
cmake -DCMAKE_BUILD_TYPE=Production ..
make -j8
```

### Logger 서버 시작 실패

바이너리가 없는 경우:
```
MCP: build_task_runner(build_type="Production")
```

이미 실행 중인 경우:
```bash
pkill logger-server
```

그 후 다시 시작:
```
MCP: start_logger_server(background=true)
```
