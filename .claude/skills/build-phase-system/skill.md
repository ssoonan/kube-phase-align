# Skill: Build Phase System

Phase System (Phase Daemon + NRI Plugins)을 빌드하고 배포하는 전문가입니다.

## 개요

Phase System은 두 가지 주요 컴포넌트로 구성됩니다:

1. **Phase Daemon**: Task에게 T0 시간을 계산하여 제공하는 서비스
2. **NRI Plugins**:
   - `01-nri-phase-hook`: Task container에 LD_PRELOAD와 phase hook library를 자동 주입
   - `02-nri-core-binding`: Task container를 특정 CPU core에 바인딩

## 폴더 구조

```
phase-system/
├── deployment/
│   ├── docker/
│   │   ├── Dockerfile.nri           # NRI Plugin 이미지 (hook + 2 plugins)
│   │   ├── Dockerfile.daemon        # Phase Daemon 이미지
│   │   └── build-images.sh          # 통합 빌드 스크립트
│   └── k8s/
│       ├── nri-phase-hook-daemonset.yaml    # NRI DaemonSet
│       ├── phase-daemon-deployment.yaml     # Phase Daemon Deployment
│       ├── deploy.sh                        # K8s 배포 스크립트
│       └── undeploy.sh                      # K8s 제거 스크립트
├── hooks/
│   ├── main.go                      # NRI Phase Hook plugin
│   ├── phase_client.c/h             # Phase daemon client
│   └── libphase_hook.c              # LD_PRELOAD hook library
├── nri_core_binding.go              # NRI Core Binding plugin
├── cmd/daemon/                      # Phase Daemon source
└── pkg/                             # Shared packages
```

---

## 빌드 프로세스

### 1. Docker 이미지 빌드

Phase system 디렉토리로 이동:
```bash
cd phase-system
```

#### 모든 이미지 빌드 (NRI + Daemon)
```bash
./deployment/docker/build-images.sh all
```

#### NRI Plugin만 빌드
```bash
./deployment/docker/build-images.sh nri
```

**빌드 결과**:
- Image: `ghcr.io/snu-rtos/rtacc:nri`
- 포함 내용:
  - `/opt/nri/hooks/libphase_hook.so` (21KB)
  - `/opt/nri/plugins/01-nri-phase-hook` (7.2MB)
  - `/opt/nri/plugins/02-nri-core-binding` (7.2MB)

#### Phase Daemon만 빌드
```bash
./deployment/docker/build-images.sh daemon
```

**빌드 결과**:
- Image: `ghcr.io/snu-rtos/rtacc:phase-daemon`
- 포함 내용:
  - `/usr/local/bin/phase-daemon` (50MB)

---

### 2. 이미지 Registry Push

빌드와 동시에 GitHub Container Registry로 push:

```bash
# 모든 이미지 빌드 및 push
./deployment/docker/build-images.sh all true

# NRI만 빌드 및 push
./deployment/docker/build-images.sh nri true

# Daemon만 빌드 및 push
./deployment/docker/build-images.sh daemon true
```

**사전 요구사항**:
- GitHub 로그인: `docker login ghcr.io`
- Repository 권한 필요

---

### 3. K3s에 이미지 Import (로컬 테스트용)

Registry push 대신 로컬 K3s에 직접 import:

```bash
# NRI 이미지 import
docker save ghcr.io/snu-rtos/rtacc:nri | sudo k3s ctr images import -

# Daemon 이미지 import
docker save ghcr.io/snu-rtos/rtacc:phase-daemon | sudo k3s ctr images import -
```

**확인**:
```bash
sudo k3s ctr images list | grep rtacc
```

---

## K8s 배포 프로세스

### 1. 전체 배포 (NRI + Daemon)

```bash
cd phase-system
./deployment/k8s/deploy.sh all
```

**배포 내용**:
1. **NRI DaemonSet** (namespace: `kube-system`)
   - InitContainer: Host에 파일 복사
     - `/opt/nri/hooks/libphase_hook.so`
     - `/opt/nri/plugins/01-nri-phase-hook`
     - `/opt/nri/plugins/02-nri-core-binding`
   - Main Container: Phase Hook Plugin 실행
   - Sidecar Container: Core Binding Plugin 실행

2. **Phase Daemon** (namespace: `rtacc`)
   - Deployment (1 replica)
   - Service (ClusterIP: None)

**배포 검증**:
```bash
# NRI DaemonSet 확인
kubectl get pods -n kube-system -l app=nri-phase-hook

# Phase Daemon 확인
kubectl get pods -n rtacc -l app=phase-daemon

# Host 파일 확인
ls -la /opt/nri/hooks/
ls -la /opt/nri/plugins/
```

**예상 출력**:
```
# NRI DaemonSet
NAME                   READY   STATUS    RESTARTS   AGE
nri-phase-hook-xxxxx   2/2     Running   0          1m

# Phase Daemon
NAME                            READY   STATUS    RESTARTS   AGE
phase-daemon-xxxxxxxxxx-xxxxx   1/1     Running   0          1m

# Host files
-rw-r--r-- 1 root root 21344 libphase_hook.so
-rwxr-xr-x 1 root root 7.2M  01-nri-phase-hook
-rwxr-xr-x 1 root root 7.2M  02-nri-core-binding
```

---

### 2. 개별 배포

#### NRI DaemonSet만 배포
```bash
./deployment/k8s/deploy.sh nri
```

#### Phase Daemon만 배포
```bash
./deployment/k8s/deploy.sh daemon
```

---

### 3. 배포 제거

```bash
# 전체 제거
./deployment/k8s/undeploy.sh all

# NRI만 제거
./deployment/k8s/undeploy.sh nri

# Daemon만 제거
./deployment/k8s/undeploy.sh daemon
```

**주의**: NRI 제거 후에도 host의 `/opt/nri/` 파일은 남아있습니다.
완전히 제거하려면:
```bash
sudo rm -rf /opt/nri/hooks /opt/nri/plugins
```

---

## 로그 확인

### NRI Phase Hook Plugin
```bash
kubectl logs -n kube-system -l app=nri-phase-hook -c nri-phase-hook --tail=50
```

**예상 로그**:
```
[PhaseHookPlugin] Starting NRI plugin: phase-hook
[PhaseHookPlugin] Configured: runtime=containerd, version=v2.1.5-k3s1.33
[PhaseHookPlugin] Injected LD_PRELOAD hook for task detection
  LD_PRELOAD=/opt/nri/hooks/libphase_hook.so
  TASK_NAME=detection
  Auto-mounted: /opt/nri/hooks/libphase_hook.so (ro)
```

### NRI Core Binding Plugin
```bash
kubectl logs -n kube-system -l app=nri-phase-hook -c nri-core-binding --tail=50
```

**예상 로그**:
```
[CoreBinding] Starting NRI plugin: core-binding
[CoreBinding] Configured: runtime=containerd, version=v2.1.5-k3s1.33
[CoreBinding] Bound container to CPU core 17: detection-xxxxx
```

### Phase Daemon
```bash
kubectl logs -n rtacc -l app=phase-daemon --tail=50
```

**예상 로그**:
```
2026/01/14 10:42:39 Received request for task: detection
2026/01/14 10:42:39 Task detection: T0 = 1198771.600000000 (sec.nsec), Phase offset = 0 us (0 ns)
```

---

## 문제 해결

### 1. 이미지 빌드 실패

**증상**: Docker build 에러

**원인**: Build context 문제 또는 Go 모듈 다운로드 실패

**해결**:
```bash
# phase-system 디렉토리에서 실행했는지 확인
pwd
# 예상: /home/.../task-runner/phase-system

# 다시 빌드
./deployment/docker/build-images.sh all
```

### 2. NRI DaemonSet Pod이 CrashLoopBackOff

**증상**:
```bash
kubectl get pods -n kube-system -l app=nri-phase-hook
# STATUS: CrashLoopBackOff
```

**원인**: NRI socket이 없거나 권한 문제

**해결**:
```bash
# NRI socket 확인
ls -la /var/run/nri/nri.sock

# NRI가 비활성화되어 있으면 K3s 재시작 필요
# /var/lib/rancher/k3s/agent/etc/containerd/config.toml 확인
```

### 3. Phase Daemon이 T0를 계산하지 않음

**증상**: Phase daemon 로그에 아무것도 없음

**원인**: ConfigMap `phase-offsets`가 없음

**해결**:
```bash
# ConfigMap 확인
kubectl get configmap phase-offsets -n rtacc

# 없으면 K8s 인프라 재배포
cd ../..  # task-runner 디렉토리로 이동
./deployment/k8s/deploy-setup.sh
```

### 4. Task container에 LD_PRELOAD가 주입되지 않음

**증상**:
```bash
kubectl exec -n rtacc detection-xxxxx -- env | grep LD_PRELOAD
# 아무것도 출력 안 됨
```

**원인**: NRI plugin이 실행되지 않음

**확인**:
```bash
# NRI DaemonSet 상태
kubectl get pods -n kube-system -l app=nri-phase-hook

# NRI plugin 로그
kubectl logs -n kube-system -l app=nri-phase-hook -c nri-phase-hook
```

**해결**:
```bash
# DaemonSet 재배포
./deployment/k8s/undeploy.sh nri
./deployment/k8s/deploy.sh nri
```

---

## 전체 워크플로우 (처음부터 끝까지)

### Step 1: 이미지 빌드
```bash
cd phase-system
./deployment/docker/build-images.sh all
```

### Step 2: K3s에 Import (로컬 테스트)
```bash
docker save ghcr.io/snu-rtos/rtacc:nri | sudo k3s ctr images import -
docker save ghcr.io/snu-rtos/rtacc:phase-daemon | sudo k3s ctr images import -
```

또는 Registry에 Push:
```bash
./deployment/docker/build-images.sh all true
```

### Step 3: K8s 배포
```bash
./deployment/k8s/deploy.sh all
```

### Step 4: 검증
```bash
# NRI DaemonSet
kubectl get pods -n kube-system -l app=nri-phase-hook

# Phase Daemon
kubectl get pods -n rtacc -l app=phase-daemon

# Host 파일
ls -la /opt/nri/hooks/
ls -la /opt/nri/plugins/

# NRI plugin 로그
kubectl logs -n kube-system -l app=nri-phase-hook -c nri-phase-hook --tail=20

# Phase daemon 로그
kubectl logs -n rtacc -l app=phase-daemon --tail=20
```

### Step 5: Task 배포 및 테스트
```bash
# Detection task 배포
cd ../..  # task-runner 디렉토리
kubectl apply -f deployment/k8s/20-detection-deployment.yaml

# 환경변수 확인
kubectl exec -n rtacc detection-xxxxx -- env | grep -E 'LD_PRELOAD|TASK_NAME'

# Phase daemon 로그 확인 (T0 계산)
kubectl logs -n rtacc -l app=phase-daemon --tail=50 | grep detection

# Task 로그 확인 (arrival time)
cat logs/k8s/individual_task_detection.csv | head -5
```

---

## 요약

### 빌드 명령어
```bash
# 모든 이미지 빌드
cd phase-system
./deployment/docker/build-images.sh all

# 빌드 및 push
./deployment/docker/build-images.sh all true
```

### 배포 명령어
```bash
# 전체 배포
./deployment/k8s/deploy.sh all

# 개별 배포
./deployment/k8s/deploy.sh nri
./deployment/k8s/deploy.sh daemon
```

### 제거 명령어
```bash
# 전체 제거
./deployment/k8s/undeploy.sh all

# Host 파일 완전 제거
sudo rm -rf /opt/nri/
```

### 검증 명령어
```bash
# Pod 상태
kubectl get pods -n kube-system -l app=nri-phase-hook
kubectl get pods -n rtacc -l app=phase-daemon

# 로그 확인
kubectl logs -n kube-system -l app=nri-phase-hook -c nri-phase-hook
kubectl logs -n rtacc -l app=phase-daemon
```

---

## 다음 단계

Phase System 배포가 완료되면:
1. **Task 배포**: `/debug-single-task` skill 사용
2. **전체 실험**: `/run-k8s-experiment` skill 사용
3. **결과 분석**: `/analyze-results` skill 사용
