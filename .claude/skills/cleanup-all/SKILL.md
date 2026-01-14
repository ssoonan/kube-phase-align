# Skill: Cleanup All

당신은 실험 환경을 완전히 정리하는 전문가입니다.

## 정리 순서

### 1. 실행 중인 프로세스 종료

#### 1.1 모든 Task 및 Logger 종료

```
MCP: force_kill_processes(pattern="task-runner|logger-server")
```

**종료 대상**:
- task-runner 프로세스 (detection, lidar-grabber, localization, ekf, sfm, lane, planner)
- logger-server 프로세스

**확인**:
```bash
ps aux | grep -E "task-runner|logger-server"
```

**예상 결과**: 프로세스가 없어야 함 (grep 자신만 출력)

#### 1.2 특정 Task만 종료 (선택적)

Detection만 종료:
```
MCP: force_kill_processes(pattern="task-runner.*detection")
```

Logger만 종료:
```
MCP: force_kill_processes(pattern="logger-server")
```

**주의**: 패턴은 정규표현식 사용 가능

---

### 2. 로그 및 공유 메모리 정리

#### 2.1 모든 로그 정리

```
MCP: cleanup_logs(targets=["local", "k8s", "shm"])
```

**정리 대상**:
- `local`: `logs/*.txt`, `logs/*.log` (Native 환경 로그)
- `k8s`: `logs/k8s/` (Kubernetes 실험 로그)
- `shm`: `/dev/shm/rtacc/*` (공유 메모리 버퍼)

**디스크 절약**: 수 GB의 로그 파일 삭제

#### 2.2 부분 정리 (선택적)

Native 로그만 정리:
```
MCP: cleanup_logs(targets=["local"])
```

K8s 로그만 정리:
```
MCP: cleanup_logs(targets=["k8s"])
```

공유 메모리만 정리:
```
MCP: cleanup_logs(targets=["shm"])
```

#### 2.3 정리 확인

```bash
# Native 로그 확인
ls -lh logs/*.txt

# K8s 로그 확인
ls -lh logs/k8s/

# 공유 메모리 확인
ls -lh /dev/shm/rtacc/
```

**예상 결과**: 디렉토리가 비어있거나 파일이 없어야 함

---

### 3. K8s 리소스 정리

#### 3.1 모든 K8s 리소스 삭제

```
MCP: cleanup_k8s_resources()
```

**삭제 대상**:
- Namespace: `rtacc`
- Deployments: detection, lidar-grabber, localization, ekf, sfm, lane, planner
- Services: logger-server, phase-daemon
- ConfigMaps: phase-offsets
- PersistentVolumeClaims: rtacc-logs-pvc
- PersistentVolumes: rtacc-logs-pv

**소요 시간**: 약 10-30초

#### 3.2 삭제 확인

```bash
kubectl get all -n rtacc
```

**예상 출력**:
```
No resources found in rtacc namespace.
```

또는:
```
Error from server (NotFound): namespaces "rtacc" not found
```

**추가 확인**:
```bash
# PVC 확인
kubectl get pvc -n rtacc

# ConfigMap 확인
kubectl get configmap -n rtacc

# PV 확인 (namespace 무관)
kubectl get pv | grep rtacc
```

**모두 "No resources found" 또는 결과 없음이어야 함**

---

### 4. Docker 리소스 정리 (선택적)

#### 4.1 사용하지 않는 이미지 삭제

```bash
docker image prune -a
```

**경고**: `-a` 플래그는 사용 중이지 않은 모든 이미지 삭제

**안전한 방법** (RTACC 이미지만):
```bash
docker images | grep rtacc
docker rmi <image_id>
```

#### 4.2 Dangling 이미지 삭제

```bash
docker image prune
```

**대상**: `<none>` 태그 이미지 (빌드 중간 산물)

#### 4.3 컨테이너 정리

```bash
# 중지된 컨테이너 삭제
docker container prune

# 모든 컨테이너 강제 삭제 (주의!)
docker ps -a | grep rtacc
docker rm -f <container_id>
```

---

### 5. 빌드 산물 정리 (선택적)

#### 5.1 CMake 빌드 디렉토리

```bash
rm -rf build/
mkdir build
```

**대상**: 컴파일된 바이너리, 오브젝트 파일

**재빌드 필요**: 정리 후 재빌드 필요

#### 5.2 Phase Hook 라이브러리

```bash
cd phase-system/hooks
make clean
```

**대상**: `libphase_hook.so`, 오브젝트 파일

#### 5.3 Go 빌드 캐시 (Phase Daemon)

```bash
cd phase-system
go clean -cache
rm -rf bin/
```

**대상**: Phase daemon 바이너리, Go 빌드 캐시

---

### 6. 시스템 설정 복원 (선택적)

#### 6.1 CPU 주파수 Governor 복원

```bash
# 현재 설정 확인
cat /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor

# Performance → Powersave 복원
for cpu in /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor; do
    echo powersave | sudo tee $cpu
done
```

**주의**: 실시간 실험 후 전력 절약을 위해 복원

#### 6.2 RT Scheduler 설정 복원

```bash
# 현재 설정 확인
cat /proc/sys/kernel/sched_rt_runtime_us

# -1 (무제한) → 950000 (기본값) 복원
echo 950000 | sudo tee /proc/sys/kernel/sched_rt_runtime_us
```

**의미**: RT task에 CPU 시간 95%만 할당 (시스템 응답성 보장)

#### 6.3 IRQ Affinity 복원

```bash
# 모든 IRQ를 모든 CPU로 복원
for irq in /proc/irq/*/smp_affinity; do
    echo ffffffff | sudo tee $irq 2>/dev/null
done
```

**의미**: 인터럽트를 모든 CPU에서 처리

---

### 7. 디스크 공간 확인

#### 7.1 정리 전후 비교

**정리 전**:
```bash
du -sh logs/
du -sh /dev/shm/rtacc/
du -sh build/
```

**정리 후**:
```bash
du -sh logs/
du -sh /dev/shm/rtacc/
du -sh build/
```

**예상 절약**: 5-10 GB (실험 로그 크기에 따라)

#### 7.2 전체 디스크 사용량

```bash
df -h
```

**확인 항목**:
- `/` (루트 파티션)
- `/dev/shm` (공유 메모리, tmpfs)

---

### 8. 완전 정리 스크립트 (All-in-One)

모든 정리를 한 번에:

```bash
# 1. 프로세스 종료
MCP: force_kill_processes(pattern="task-runner|logger-server")

# 2. 로그 정리
MCP: cleanup_logs(targets=["local", "k8s", "shm"])

# 3. K8s 리소스 정리
MCP: cleanup_k8s_resources()

# 4. 확인
kubectl get pods -n rtacc
ls /dev/shm/rtacc/
ls logs/
```

**예상 소요 시간**: 1-2분

---

## 정리 확인 체크리스트

### Native 환경
- [ ] task-runner 프로세스 없음
- [ ] logger-server 프로세스 없음
- [ ] `logs/*.txt` 파일 없음
- [ ] `/dev/shm/rtacc/` 디렉토리 비어있음

### Kubernetes 환경
- [ ] `kubectl get pods -n rtacc` → "No resources found"
- [ ] `kubectl get svc -n rtacc` → "No resources found"
- [ ] `kubectl get pvc -n rtacc` → "No resources found"
- [ ] `logs/k8s/` 디렉토리 비어있음

### 시스템 설정 (선택적)
- [ ] CPU governor → `powersave` (전력 절약)
- [ ] RT scheduler runtime → `950000` (기본값)
- [ ] IRQ affinity → 모든 CPU (`ffffffff`)

---

## 문제 해결

### 프로세스가 종료되지 않음

**원인**: SIGTERM 무시

**해결**:
```bash
# SIGKILL 사용 (강제 종료)
MCP: force_kill_processes(pattern="task-runner|logger-server")
```

**참고**: MCP의 `force_kill_processes`는 `pkill -9` (SIGKILL) 사용

### /dev/shm 파일이 삭제 안 됨

**원인**: Permission denied

**확인**:
```bash
ls -l /dev/shm/rtacc/
```

**해결**:
```bash
# MCP cleanup_logs는 sudo로 실행
MCP: cleanup_logs(targets=["shm"])

# 또는 수동 삭제
sudo rm -rf /dev/shm/rtacc/*
```

### K8s Namespace가 Terminating 상태로 멈춤

**원인**: Finalizer가 있는 리소스

**확인**:
```bash
kubectl get namespace rtacc -o yaml | grep finalizers
```

**해결**:
```bash
# Finalizer 제거
kubectl patch namespace rtacc -p '{"metadata":{"finalizers":[]}}' --type=merge

# 또는 강제 삭제
kubectl delete namespace rtacc --force --grace-period=0
```

### PV가 삭제되지 않음

**원인**: PVC가 먼저 삭제되지 않음

**확인**:
```bash
kubectl get pv | grep rtacc
kubectl get pvc -n rtacc
```

**해결**:
```bash
# PVC 먼저 삭제
kubectl delete pvc rtacc-logs-pvc -n rtacc --force --grace-period=0

# PV 수동 삭제
kubectl delete pv rtacc-logs-pv --force --grace-period=0
```

---

## 정리 후 다음 단계

### 새 실험 시작

1. **Native 환경**:
   ```
   /setup-native-env
   /run-native-experiment
   ```

2. **K8s 환경**:
   ```
   /run-k8s-experiment
   ```

### 시스템 재부팅 (권장)

완전한 초기화를 위해:

```bash
sudo reboot
```

**이유**:
- 메모리 누수 정리
- 커널 파라미터 기본값 복원
- tmpfs 완전 정리

---

## 주의사항

### 1. 로그 백업

정리 전 중요한 로그 백업:

```bash
# Native 로그
tar -czf backup_native_$(date +%Y%m%d_%H%M%S).tar.gz logs/*.txt

# K8s 로그
tar -czf backup_k8s_$(date +%Y%m%d_%H%M%S).tar.gz logs/k8s/

# 백업 위치
mkdir -p ~/backups/rtacc/
mv backup_*.tar.gz ~/backups/rtacc/
```

### 2. 실험 데이터 보존

분석 결과 보존:

```bash
# Statistics CSV
cp logs/statistics.csv ~/backups/rtacc/statistics_$(date +%Y%m%d).csv

# Percentiles
cp experiments/*/chain_percentiles.csv ~/backups/rtacc/

# Plots
cp -r logs/plots/ ~/backups/rtacc/plots_$(date +%Y%m%d)/
```

### 3. 점진적 정리

한 번에 모두 정리하지 말고 단계적으로:

1. 프로세스 종료
2. 확인
3. 로그 정리
4. 확인
5. K8s 리소스 정리
6. 확인

**이유**: 문제 발생 시 어느 단계에서 발생했는지 파악 용이

---

## 완료!

정리가 완료되었습니다. 다음 실험을 시작할 준비가 되었습니다.

**관련 Skills**:
- 새 실험 시작: `/setup-native-env`, `/run-native-experiment`, `/run-k8s-experiment`
- 결과 분석: `/analyze-results`
- 디버깅: `/debug-single-task`
