# Skill: Run K8s Experiment

당신은 Kubernetes 환경에서 Data Age 변이 실험을 실행하는 전문가입니다.

## 실행 순서

### 1. Docker 이미지 빌드 (필요 시)

#### 1.1 실험 중 (빠른 빌드 - amd64만)

```
MCP: build_docker_images(arch="amd64", push=true)
```

**사용 시점**: 코드 수정 후 빠르게 테스트할 때

#### 1.2 완료 시 (전체 아키텍처)

```
MCP: build_docker_images(arch=None, push=true)
```

**사용 시점**: 최종 릴리스, 모든 플랫폼 지원 필요 시

**빌드 시간**:
- amd64만: ~5-10분
- 전체 (amd64 + arm64): ~15-20분

---

### 2. Phase Daemon 이미지 재빌드 (필요 시)

Phase daemon 코드를 수정했다면:

```
MCP: rebuild_phase_daemon_image()
```

**참고**: 이미지는 `ghcr.io/snu-rtos/phase-daemon:latest`로 푸시됩니다.

---

### 3. K8s 인프라 배포

#### 3.1 Phase Daemon 포함 배포

```
MCP: deploy_k8s_infrastructure(include_phase_daemon=true)
```

**배포 내용**:
- Namespace: `rtacc`
- PersistentVolume/PersistentVolumeClaim: 로그 저장용
- Logger server (UDP 수신)
- Phase daemon (UDS 서버)

#### 3.2 배포 확인

```bash
kubectl get pods -n rtacc
```

**예상 출력**:
```
NAME                            READY   STATUS    RESTARTS   AGE
logger-server-xxx               1/1     Running   0          10s
phase-daemon-xxx                1/1     Running   0          10s
```

**문제 발생 시**:
```bash
# Pod 상태 상세 확인
kubectl describe pod <pod-name> -n rtacc

# 로그 확인
kubectl logs <pod-name> -n rtacc
```

---

### 4. 로그 정리

이전 실험 로그 삭제:

```
MCP: cleanup_logs(targets=["k8s"])
```

**정리 대상**: `logs/k8s/` 디렉토리

---

### 5. 실험 실행

#### 5.1 Baseline (Random Phase)

Phase alignment 없이 실행하여 baseline 성능 측정:

```
MCP: run_k8s_experiment(
    scenario="1",
    num_runs=20,
    exec_time=30,
    in_phase=false
)
```

**Parameters**:
- `scenario`: 실험 시나리오 번호 (1, 2, 3, ...)
- `num_runs`: 반복 실행 횟수 (20회 권장)
- `exec_time`: 각 실행의 지속 시간 (초)
- `in_phase`: Phase alignment 비활성화

**실행 시간**: 약 10-15분 (20 runs × 30s + 배포 오버헤드)

**결과 저장**: `logs/k8s/experiment_YYYYMMDD_HHMMSS_baseline_scenario1/`

#### 5.2 Phase Alignment (NRI Plugin)

Phase alignment 활성화하여 In-Phase 성능 측정:

```
MCP: run_k8s_experiment(
    scenario="1",
    num_runs=20,
    exec_time=30,
    in_phase=true
)
```

**차이점**: NRI plugin이 각 컨테이너의 phase offset을 설정

**실행 시간**: 약 10-15분

**결과 저장**: `logs/k8s/experiment_YYYYMMDD_HHMMSS_inphase_scenario1/`

---

### 6. 실시간 모니터링 (Optional)

#### 6.1 Pod 상태 확인

```bash
watch -n 1 kubectl get pods -n rtacc
```

**기대 동작**:
- 각 run마다 task pod들이 생성됨
- 30초 실행 후 Completed 상태로 전환
- 다음 run을 위해 pod 삭제 및 재생성

#### 6.2 실험 진행 상황

```bash
# 현재 run 확인
ls -lt logs/k8s/experiment_*/run_*/

# 최신 로그 확인
tail -f logs/k8s/experiment_*/run_*/e2e_response_chain_*.txt
```

#### 6.3 Phase Daemon 로그

```bash
kubectl logs -n rtacc -l app=phase-daemon --tail=50 -f
```

**확인 사항**:
- Task별 T0 계산 로그
- Phase offset 전송 로그
- 에러 메시지 확인

---

### 7. 결과 분석

#### 7.1 Percentile 분석 실행

```bash
python experiments/analysis/chain_percentile_analysis.py logs/k8s/experiment_YYYYMMDD_HHMMSS_*
```

**생성 파일**:
- `logs/k8s/experiment_*/chain_percentiles.csv`: 통계 요약
- `logs/k8s/experiment_*/plots/*.png`: 히스토그램

#### 7.2 결과 해석

**Baseline (Random Phase)**:
```csv
chain_id,run_id,p50,p95,p99,p999,max
1,1,150.2,180.5,195.3,210.8,350.4
1,2,148.9,179.2,193.1,208.5,380.2
...
```
→ **max 값이 run마다 변동** (Data age 변이 발생)

**In-Phase (Phase Alignment)**:
```csv
chain_id,run_id,p50,p95,p99,p999,max
1,1,150.1,180.3,195.2,210.5,215.8
1,2,150.3,180.1,195.0,210.3,216.1
...
```
→ **max 값이 일정** (Data age 변이 제거)

#### 7.3 시각적 비교

```bash
# Baseline 히스토그램
ls logs/k8s/experiment_*_baseline_*/plots/chain_1_e2e_hist.png

# In-Phase 히스토그램
ls logs/k8s/experiment_*_inphase_*/plots/chain_1_e2e_hist.png
```

**Image 확인**:
```
Read: logs/k8s/experiment_20260114_120000_baseline_scenario1/plots/chain_1_e2e_hist.png
Read: logs/k8s/experiment_20260114_130000_inphase_scenario1/plots/chain_1_e2e_hist.png
```

---

### 8. 다중 시나리오 실험

여러 시나리오를 연속 실행:

```bash
# Scenario 1 (Baseline + In-Phase)
MCP: run_k8s_experiment(scenario="1", num_runs=20, exec_time=30, in_phase=false)
MCP: run_k8s_experiment(scenario="1", num_runs=20, exec_time=30, in_phase=true)

# Scenario 2 (다른 워크로드)
MCP: run_k8s_experiment(scenario="2", num_runs=20, exec_time=30, in_phase=false)
MCP: run_k8s_experiment(scenario="2", num_runs=20, exec_time=30, in_phase=true)
```

**총 실험 시간**: 약 40-60분 (4 experiments)

---

## 문제 해결

### Pod이 ImagePullBackOff 상태

**원인**: Docker 이미지가 registry에 없음

**해결**:
```
MCP: build_docker_images(arch="amd64", push=true)
```

**확인**:
```bash
kubectl describe pod <pod-name> -n rtacc | grep Image
```

### Phase Daemon이 CrashLoopBackOff

**원인 1**: ConfigMap이 없음

**확인**:
```bash
kubectl get configmap phase-offsets -n rtacc
```

**해결**:
```
MCP: deploy_k8s_infrastructure(include_phase_daemon=true)
```

**원인 2**: UDS socket 경로 문제

**확인**:
```bash
kubectl logs phase-daemon-xxx -n rtacc
```

**로그에서 찾을 내용**: `/dev/shm/phase-daemon.sock` 생성 실패

### Task Pod이 Pending 상태

**원인**: PVC가 바인딩되지 않음

**확인**:
```bash
kubectl get pvc -n rtacc
```

**해결**:
```bash
# PV/PVC 재생성
MCP: cleanup_k8s_resources()
MCP: deploy_k8s_infrastructure(include_phase_daemon=true)
```

### 실험이 중간에 멈춤

**원인**: Logger server가 죽음

**확인**:
```bash
kubectl get pods -n rtacc -l app=logger-server
```

**해결**:
```bash
# Logger 재시작
kubectl delete pod -n rtacc -l app=logger-server
# Pod이 자동 재생성됨 (Deployment)
```

---

## 고급 설정

### 1. Phase Offset 조정

ConfigMap 수정으로 phase offset 변경:

```bash
kubectl edit configmap phase-offsets -n rtacc
```

**예시**:
```yaml
data:
  detection.phase: "50000"  # 42000 → 50000 (microseconds)
  detection.period: "200"
  detection.hyperperiod: "6600"
```

**적용**:
```bash
# Phase daemon 재시작 (ConfigMap reload)
kubectl rollout restart deployment phase-daemon -n rtacc
```

### 2. 실행 시간 조정

더 긴 실험:

```
MCP: run_k8s_experiment(
    scenario="1",
    num_runs=10,
    exec_time=60,
    in_phase=true
)
```

**Trade-off**:
- 실행 시간 ↑ → 데이터 포인트 ↑ → 통계적 신뢰도 ↑
- 실행 시간 ↑ → 총 실험 시간 ↑

### 3. 로그 레벨 조정

Debug 모드로 task 실행:

```bash
# Task YAML에서 환경변수 추가
kubectl edit deployment detection -n rtacc

# 추가할 내용:
env:
  - name: PHASE_HOOK_DEBUG
    value: "1"
```

**결과**: Phase hook 상세 로그 출력

---

## 다음 단계

- 결과 분석: `/analyze-results`
- 정리 작업: `/cleanup-all`
- Native 실험: `/run-native-experiment`
