# Phase System Deployment

Phase System의 Docker 이미지 빌드 및 K8s 배포를 위한 통합 디렉토리입니다.

## 디렉토리 구조

```
deployment/
├── docker/
│   ├── Dockerfile.nri           # NRI Plugin 이미지
│   ├── Dockerfile.daemon        # Phase Daemon 이미지
│   └── build-images.sh          # 통합 빌드 스크립트 ⭐
└── k8s/
    ├── nri-phase-hook-daemonset.yaml    # NRI DaemonSet
    ├── phase-daemon-deployment.yaml     # Phase Daemon Deployment
    ├── deploy.sh                        # K8s 배포 스크립트 ⭐
    └── undeploy.sh                      # K8s 제거 스크립트
```

---

## Quick Start

### 1. 이미지 빌드 및 Import

```bash
# phase-system 디렉토리에서 실행
cd phase-system

# 모든 이미지 빌드
./deployment/docker/build-images.sh all

# K3s에 import
docker save ghcr.io/snu-rtos/rtacc:nri | sudo k3s ctr images import -
docker save ghcr.io/snu-rtos/rtacc:phase-daemon | sudo k3s ctr images import -
```

### 2. K8s 배포

```bash
# 전체 배포 (NRI + Daemon)
./deployment/k8s/deploy.sh all
```

### 3. 검증

```bash
# Pod 상태 확인
kubectl get pods -n kube-system -l app=nri-phase-hook
kubectl get pods -n rtacc -l app=phase-daemon

# Host 파일 확인
ls -la /opt/nri/hooks/
ls -la /opt/nri/plugins/
```

---

## 상세 사용법

### Docker 이미지 빌드

#### 모든 이미지 빌드
```bash
./deployment/docker/build-images.sh all
```

#### NRI Plugin만 빌드
```bash
./deployment/docker/build-images.sh nri
```

**결과**: `ghcr.io/snu-rtos/rtacc:nri`
- `/opt/nri/hooks/libphase_hook.so` (Phase hook library)
- `/opt/nri/plugins/01-nri-phase-hook` (LD_PRELOAD injection)
- `/opt/nri/plugins/02-nri-core-binding` (CPU core binding)

#### Phase Daemon만 빌드
```bash
./deployment/docker/build-images.sh daemon
```

**결과**: `ghcr.io/snu-rtos/rtacc:phase-daemon`
- `/usr/local/bin/phase-daemon` (T0 calculation service)

#### Registry Push
```bash
# 빌드 및 push
./deployment/docker/build-images.sh all true
```

---

### K8s 배포

#### 전체 배포
```bash
./deployment/k8s/deploy.sh all
```

**배포 내용**:
1. **NRI DaemonSet** (kube-system namespace)
   - Phase Hook Plugin (LD_PRELOAD injection)
   - Core Binding Plugin (CPU affinity)
2. **Phase Daemon** (rtacc namespace)

#### 개별 배포
```bash
# NRI만 배포
./deployment/k8s/deploy.sh nri

# Daemon만 배포
./deployment/k8s/deploy.sh daemon
```

#### 배포 제거
```bash
# 전체 제거
./deployment/k8s/undeploy.sh all

# Host 파일 완전 제거 (수동)
sudo rm -rf /opt/nri/
```

---

## 컴포넌트 설명

### NRI Plugin (rtacc:nri)

**역할**:
1. **Phase Hook Plugin**: Task container에 LD_PRELOAD와 TASK_NAME 환경변수 자동 주입
2. **Core Binding Plugin**: Task container를 특정 CPU core에 바인딩

**배포 방식**: DaemonSet (각 노드에 1개씩)

**실행 흐름**:
1. InitContainer: Host의 `/opt/nri/`에 파일 복사
2. Main Container: Phase Hook Plugin 실행 (`01-nri-phase-hook`)
3. Sidecar Container: Core Binding Plugin 실행 (`02-nri-core-binding`)

### Phase Daemon (rtacc:phase-daemon)

**역할**: Task에게 T0 (첫 번째 activation time) 계산 및 제공

**배포 방식**: Deployment (1 replica)

**통신 방식**: Unix Domain Socket (`/dev/shm/rtacc/phase-daemon.sock`)

**입력**: ConfigMap `phase-offsets` (task별 phase offset, period, hyperperiod)

---

## 로그 확인

### NRI Phase Hook Plugin
```bash
kubectl logs -n kube-system -l app=nri-phase-hook -c nri-phase-hook --tail=50
```

### NRI Core Binding Plugin
```bash
kubectl logs -n kube-system -l app=nri-phase-hook -c nri-core-binding --tail=50
```

### Phase Daemon
```bash
kubectl logs -n rtacc -l app=phase-daemon --tail=50
```

---

## 문제 해결

### NRI DaemonSet이 CrashLoopBackOff

**원인**: NRI socket이 없음

**확인**:
```bash
ls -la /var/run/nri/nri.sock
```

**해결**: K3s containerd config에서 NRI 활성화 필요

### Task에 LD_PRELOAD가 주입되지 않음

**원인**: NRI plugin이 실행되지 않음

**확인**:
```bash
kubectl get pods -n kube-system -l app=nri-phase-hook
kubectl logs -n kube-system -l app=nri-phase-hook -c nri-phase-hook
```

**해결**:
```bash
./deployment/k8s/undeploy.sh nri
./deployment/k8s/deploy.sh nri
```

### Phase Daemon이 T0를 계산하지 않음

**원인**: ConfigMap `phase-offsets`가 없음

**확인**:
```bash
kubectl get configmap phase-offsets -n rtacc
```

**해결**: K8s 인프라 재배포 (`../../deployment/k8s/deploy-setup.sh`)

---

## 기존 파일과의 관계

### 기존 파일 (Deprecated)
- `phase-system/hooks/Dockerfile` → `deployment/docker/Dockerfile.nri`로 통합
- `phase-system/Dockerfile.daemon` → `deployment/docker/Dockerfile.daemon`으로 이동
- `phase-system/hooks/build-and-deploy.sh` → `deployment/docker/build-images.sh` + `deployment/k8s/deploy.sh`로 분리

### Makefile과의 관계
- `phase-system/Makefile`: Local 빌드용 (개발 중)
- `deployment/docker/build-images.sh`: Production 이미지 빌드용 (배포)

---

## 다음 단계

Phase System 배포 후:
1. Task 배포: `kubectl apply -f ../../deployment/k8s/20-detection-deployment.yaml`
2. 검증: Detection task에 LD_PRELOAD 주입 확인
3. 로그 확인: `cat ../../logs/k8s/individual_task_detection.csv`

자세한 내용은 `../.claude/skills/build-phase-system/skill.md` 참고
