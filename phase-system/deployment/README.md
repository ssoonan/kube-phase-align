# Phase-system images

이 디렉터리는 phase-system의 image build만 담당한다. 전체 아키텍처와 K3s
배포 절차는 [`../README.md`](../README.md)를 따른다. Kubernetes manifest의
canonical 위치는 repository root의 `deployment/k8s/`다.

## Images

| Image tag | Contents |
|---|---|
| `ghcr.io/snu-rtos/rtacc:nri` | NRI injection/core-binding plugin, active LD_PRELOAD library, legacy OCI comparison hook |
| `ghcr.io/snu-rtos/rtacc:phase-daemon` | ConfigMap watcher and UDS Phase Daemon |

## Local ARM64 build

Repository root에서 실행한다.

```bash
sudo ./phase-system/deployment/docker/build-images.sh \
  --target all --arch arm64 --no-push
```

K3s containerd로 전달:

```bash
sudo docker save -o /tmp/kube-phase-images.tar \
  ghcr.io/snu-rtos/rtacc:nri \
  ghcr.io/snu-rtos/rtacc:phase-daemon
sudo k3s ctr images import /tmp/kube-phase-images.tar
```

개별 target은 `--target nri` 또는 `--target daemon`으로 빌드한다.
