# Phase alignment system

Kubernetes가 container를 비결정적인 시각에 시작하더라도 주기 task의 release를
절대 시각 기준 phase에 다시 정렬하는 시스템이다. Task image를 수정하지 않고
NRI로 `LD_PRELOAD` library와 환경변수를 주입하며, benchmark의 첫 job 이후
`clock_nanosleep()`을 가로채 두 번째 job부터 정렬한다.

현재 제안 방식은 **task-level `clock_nanosleep` library interposition**이다.
OCI `startContainer` hook은 논문의 container-level 비교군을 재현하기 위해서만
유지한다.

## 구성과 상태

| 경로 | 상태 | 역할 |
|---|---|---|
| `hooks/libphase_hook.c` | Active | `clock_nanosleep(TIMER_ABSTIME)` interposition |
| `hooks/phase_daemon_client.*` | Active | Phase Daemon UDS 요청 및 timespec 계산 |
| `cmd/nri-phase-hook` | Active | task Pod에 library, `LD_PRELOAD`, `TASK_NAME` 주입 |
| `cmd/nri-core-binding` | Active | Pod annotation을 container cpuset으로 변환 |
| `cmd/daemon`, `pkg/protocol` | Active | ConfigMap cache, T0 계산, UDS 응답 |
| `api`, `internal/controller`, `pkg/phase`, `config` | Retained inactive | CRD task metadata 기반 phase 계산용 Kubebuilder controller |
| `hooks/legacy/oci_hook_main.c` | Comparison | OCI `startContainer` 비교군 |
| `hooks/legacy/libphase_hook_main.c` | Archived | 중단된 `__libc_start_main` interposition prototype |
| `.devcontainer`, `Makefile`, `PROJECT`, `hack`, `test/e2e` | Retained inactive | Kubebuilder 개발 scaffold |

Kubebuilder controller는 현재 `deployment/k8s/deploy-setup.sh`가 배포하지 않는다.
향후 CRD나 Kubernetes API에서 task period, WCET, dependency 정보를 받아
`phase-offsets` ConfigMap을 자동 생성하는 경로로 남겨 둔다. Controller가 만드는
ConfigMap key는 현재 daemon protocol에 맞춰 `<task>.phase`, `<task>.period`를 쓴다.

## Active architecture

```mermaid
flowchart LR
    subgraph CP[Control plane / configuration]
        CRD[Realtime CRDs<br/>retained, not deployed] -. future .-> CTRL[Kubebuilder controller<br/>phase calculator]
        STATIC[08-phase-daemon-configmap.yaml<br/>current source]
        CTRL -. writes .-> CM[(phase-offsets ConfigMap)]
        STATIC --> CM
    end

    subgraph NODE[Worker node]
        CM -->|watch| DAEMON[Phase Daemon]
        DAEMON -->|cache: phase, period| UDS[/phase-daemon.sock/]
        KUBELET[kubelet / containerd] --> NRI[NRI phase-hook plugin]
        ANN[Pod labels<br/>type=task, app=task-name] --> NRI
        NRI -->|mount libphase_hook.so<br/>set LD_PRELOAD, TASK_NAME| TASK[Task container]
        CORE[NRI core-binding plugin] -->|cpuset from core-id annotation| TASK
        TASK -->|first absolute sleep request| LIB[clock_nanosleep interposer]
        LIB -->|task name request| UDS
        UDS -->|T0, phase| LIB
        LIB -->|sleep until T0<br/>adjust later absolute sleeps| TASK
    end
```

### Release sequence

```mermaid
sequenceDiagram
    participant K as K3s/containerd
    participant N as NRI plugin
    participant T as Task process
    participant L as libphase_hook.so
    participant D as Phase Daemon

    K->>N: CreateContainer(Pod labels)
    N-->>K: LD_PRELOAD + TASK_NAME + library mount
    K->>T: exec task
    T->>T: first job and deferred initialization
    T->>L: clock_nanosleep(TIMER_ABSTIME, original target)
    L->>D: task-name over UDS
    D-->>L: next phase-aligned T0
    L->>L: store T0 - original target
    L-->>T: wake at T0 (second job)
    loop later jobs
        T->>L: original absolute target
        L-->>T: sleep until target + stored offset
    end
```

Phase Daemon은 현재 다음 식을 사용한다.

```text
T0 = ceil(now / period_i) * period_i + phase_i
```

- clock: `CLOCK_MONOTONIC`
- `<task>.phase`: microseconds
- `<task>.period`: milliseconds
- socket: `/dev/shm/rtacc/phase-daemon.sock`
- hook library on host/container: `/opt/nri/hooks/libphase_hook.so`
- NRI socket: `/var/run/nri/nri.sock`

`hyperperiod`와 `init-latency`는 현재 daemon이 사용하지 않으므로 active ConfigMap과
문서에서 제거했다.

## 왜 sleep hook인가

Container 생성 시각과 task가 첫 periodic sleep에 도달하는 시각 사이에는 image
준비, process exec, runtime 초기화 같은 변동이 남아 있다. OCI
`startContainer`에서 기다리면 이 변동보다 먼저 개입하므로 최종 task phase가
다시 흔들린다. 반면 첫 job을 수행한 뒤의 sleep을 가로채면 startup 변동이 이미
지나간 상태에서 다음 release를 절대 시각 grid에 맞출 수 있다.

Benchmark는 기본적으로 첫 job을 즉시 실행하므로 정렬 대상은 두 번째 job부터다.
E2E 분석도 warm-up/첫 job을 제외해야 한다.

## 소스 구조

```text
phase-system/
├── cmd/
│   ├── daemon/                     active Phase Daemon
│   ├── nri-phase-hook/             NRI phase injection plugin
│   └── nri-core-binding/           NRI cpuset plugin
├── hooks/
│   ├── libphase_hook.c             active clock_nanosleep interposer
│   ├── phase_daemon_client.c/.h    UDS client and time helpers
│   ├── Makefile
│   └── legacy/
│       ├── oci_hook_main.c         buildable comparison hook
│       ├── libphase_hook_main.c    archived main-hook prototype
│       └── test_main_hook.c
├── pkg/protocol/                   C/Go binary UDS protocol
├── api/, internal/controller/      retained Kubebuilder path
├── pkg/phase/                      retained phase calculator
├── config/                         CRD/RBAC/controller manifests
└── deployment/docker/              NRI and daemon images
```

Kubernetes 배포 매니페스트는 repository 상위의 `deployment/k8s/`가 canonical
위치다.

## 빌드

Active hook만 빌드:

```bash
make -C phase-system/hooks clean all
```

OCI 비교 hook까지 빌드:

```bash
make -C phase-system/hooks legacy-oci-hook
```

Go 코드 검사:

```bash
cd phase-system
go test ./...
```

ARM64 local image 빌드:

```bash
sudo ./phase-system/deployment/docker/build-images.sh \
  --target all --arch arm64 --no-push
```

NRI image는 proposed library와 OCI 비교 binary를 모두 포함한다. 기본 mode는
`ld-preload`다.

## K3s 배포

로컬 Docker image를 K3s containerd에 전달한다.

```bash
sudo docker save -o /tmp/kube-phase-images.tar \
  ghcr.io/snu-rtos/rtacc:nri \
  ghcr.io/snu-rtos/rtacc:phase-daemon
sudo k3s ctr images import /tmp/kube-phase-images.tar
```

상위 K8s manifest는 local image를 우선 사용할 수 있도록
`imagePullPolicy: IfNotPresent`를 사용한다.

```bash
./deployment/k8s/deploy-setup.sh --enable-nri --enable-phase-daemon
```

Task Pod에는 다음 label이 모두 있어야 한다.

```yaml
metadata:
  labels:
    app: sfm
    type: task
```

Core binding은 Pod template annotation으로 지정한다.

```yaml
metadata:
  annotations:
    core-id: "3"
```

## Mode와 비교군

| 설정 | NRI | Phase Daemon | Hook point | 용도 |
|---|---:|---:|---|---|
| `vanilla` | off | off | 없음 | 무보정 baseline |
| `phase + oci-hook` | on | on | OCI `startContainer` | legacy container-level 비교군 |
| `phase + ld-preload` | on | on | 첫 absolute `clock_nanosleep` | 제안 방식 |
| `in-phase` | on | on | 선택한 hook | phase=0 injection 자체 진단 |

`phase` mode는 controller를 자동 실행해 phase를 계산한다는 뜻이 아니다. 현재는
`deployment/k8s/08-phase-daemon-configmap.yaml`에 기록된 phase를 사용한다.

## 확인과 문제 해결

```bash
kubectl get pods -n rtacc -o wide
kubectl logs -n rtacc daemonset/nri-phase-hook -c nri-phase-hook
kubectl logs -n rtacc daemonset/nri-phase-hook -c nri-core-binding
kubectl logs -n rtacc daemonset/phase-daemon
sudo k3s ctr images ls | grep ghcr.io/snu-rtos/rtacc
ls -l /run/nri/nri.sock /opt/nri/hooks/libphase_hook.so
```

Task container에서 injection을 확인한다.

```bash
kubectl exec -n rtacc deploy/sfm -- sh -c \
  'printf "LD_PRELOAD=%s TASK_NAME=%s\n" "$LD_PRELOAD" "$TASK_NAME"'
```

## 정리한 파일

다음은 현재 코드와 맞지 않아 삭제했다.

- `lop_logic.py`: controller의 Go calculator와 중복되는 미참조 Python 초안
- `scripts/test-daemon.sh`: 존재하지 않는 `cmd/test-client` 참조
- `scripts/test-k3s.sh`, `test/phase-daemon-poc.yaml`: 이동 전 Dockerfile과 오래된 POC 참조
- 오래된 phase-offset sample 문서/YAML: daemon에 없는 hyperperiod 동작을 설명
- `phase-system/.github/workflows`: monorepo의 중첩 `.github`라 GitHub Actions에서 실행되지 않음

Main hook과 OCI hook은 삭제하지 않았다. 세부 상태는
[`hooks/legacy/README.md`](hooks/legacy/README.md)에 기록했다.
