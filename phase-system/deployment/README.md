# Phase-system container images

This directory contains the image build definitions for the phase system. See
the [Phase system guide](../README.md) for the architecture, NRI injection path,
and K3s deployment workflow. The canonical Kubernetes manifests are located in
the repository-level [`deployment/k8s/`](../../deployment/k8s/) directory.

## Images

| Image tag | Contents |
|---|---|
| `ghcr.io/snu-rtos/rtacc:nri` | Containerized NRI phase-injection and core-binding plugins, the active `LD_PRELOAD` interposer, and the legacy OCI comparison hook |
| `ghcr.io/snu-rtos/rtacc:phase-daemon` | ConfigMap watcher, phase cache, and Unix-domain socket server |

The NRI image is deployed as a DaemonSet. Its init container copies the hook
artifacts to `/opt/nri/hooks` on each node, while the NRI plugin containers
remain in the DaemonSet Pod and communicate with containerd through the mounted
NRI socket.

## Build and import

Run all commands from the repository root.

Build both images for a local ARM64 node without pushing them:

```bash
sudo ./phase-system/deployment/docker/build-images.sh \
  --target all --arch arm64 --no-push
```

Use `--arch amd64` for an AMD64 node. Build one image with `--target nri` or
`--target daemon`.

Import the locally built images into K3s containerd:

```bash
sudo docker save -o /tmp/kube-phase-images.tar \
  ghcr.io/snu-rtos/rtacc:nri \
  ghcr.io/snu-rtos/rtacc:phase-daemon
sudo k3s ctr images import /tmp/kube-phase-images.tar
```

Continue with the
[deployment instructions](../README.md#build-deploy-and-verify).
