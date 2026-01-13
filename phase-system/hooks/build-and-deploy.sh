#!/bin/bash
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

echo "=== Building NRI Phase Hook Image ==="
docker build -t nri-phase-hook:latest -f Dockerfile .

echo "=== Loading Image to K3s ==="
docker save nri-phase-hook:latest | sudo k3s ctr images import -

echo "=== Deploying DaemonSet ==="
kubectl apply -f ../deployment/k8s/nri-phase-hook-daemonset.yaml

echo "=== Waiting for DaemonSet rollout ==="
kubectl rollout status daemonset/nri-phase-hook -n kube-system --timeout=60s

echo "=== Verifying Installation ==="
echo ""
echo "1. DaemonSet Pods:"
kubectl get pods -n kube-system -l app=nri-phase-hook

echo ""
echo "2. Hook Library on Host:"
ls -la /opt/nri/hooks/libphase_hook.so || echo "Warning: Hook library not found on host"

echo ""
echo "3. NRI Socket:"
ls -la /var/run/nri/ || echo "Warning: NRI socket directory not found"

echo ""
echo "=== Done ==="
echo "NRI plugin is now running and will automatically inject hooks into task containers."
echo ""
echo "To test, create a task pod in the 'rtacc' namespace with label 'type: task'."
echo "The plugin will automatically inject LD_PRELOAD and mount the hook library."
