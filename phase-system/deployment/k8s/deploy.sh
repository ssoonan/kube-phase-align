#!/bin/bash
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
K8S_MANIFESTS_DIR="$SCRIPT_DIR"

# Configuration
DEPLOY_TARGET="${1:-all}"  # all, nri, daemon

echo "=== Phase System K8s Deployment ==="
echo "Deploy target: $DEPLOY_TARGET"
echo ""

# Function to deploy and wait for resource
deploy_and_wait() {
    local manifest=$1
    local resource_type=$2
    local resource_name=$3
    local namespace=$4
    local description=$5

    echo "=== Deploying $description ==="
    kubectl apply -f "$manifest"

    echo "Waiting for $resource_type/$resource_name to be ready..."
    if [ "$resource_type" = "daemonset" ]; then
        kubectl rollout status daemonset/"$resource_name" -n "$namespace" --timeout=120s
    elif [ "$resource_type" = "deployment" ]; then
        kubectl rollout status deployment/"$resource_name" -n "$namespace" --timeout=120s
    fi
    echo ""
}

# Deploy NRI Plugin DaemonSet
if [ "$DEPLOY_TARGET" = "all" ] || [ "$DEPLOY_TARGET" = "nri" ]; then
    deploy_and_wait \
        "$K8S_MANIFESTS_DIR/nri-phase-hook-daemonset.yaml" \
        "daemonset" \
        "nri-phase-hook" \
        "kube-system" \
        "NRI Plugin DaemonSet (Phase Hook + Core Binding)"
fi

# Deploy Phase Daemon
if [ "$DEPLOY_TARGET" = "all" ] || [ "$DEPLOY_TARGET" = "daemon" ]; then
    deploy_and_wait \
        "$K8S_MANIFESTS_DIR/phase-daemon-deployment.yaml" \
        "deployment" \
        "phase-daemon" \
        "rtacc" \
        "Phase Daemon"
fi

echo "=== Deployment Summary ==="
if [ "$DEPLOY_TARGET" = "all" ] || [ "$DEPLOY_TARGET" = "nri" ]; then
    echo "✓ NRI Plugin DaemonSet:"
    kubectl get pods -n kube-system -l app=nri-phase-hook -o wide
    echo ""
    echo "  Installed components:"
    echo "    - /opt/nri/hooks/libphase_hook.so"
    echo "    - /opt/nri/plugins/01-nri-phase-hook"
    echo "    - /opt/nri/plugins/02-nri-core-binding"
fi

if [ "$DEPLOY_TARGET" = "all" ] || [ "$DEPLOY_TARGET" = "daemon" ]; then
    echo "✓ Phase Daemon:"
    kubectl get pods -n rtacc -l app=phase-daemon -o wide
fi

echo ""
echo "=== Verification ==="
if [ "$DEPLOY_TARGET" = "all" ] || [ "$DEPLOY_TARGET" = "nri" ]; then
    echo "Check NRI plugins on host:"
    echo "  ls -la /opt/nri/hooks/libphase_hook.so"
    echo "  ls -la /opt/nri/plugins/"
    echo ""
fi

if [ "$DEPLOY_TARGET" = "all" ] || [ "$DEPLOY_TARGET" = "daemon" ]; then
    echo "Check Phase Daemon logs:"
    echo "  kubectl logs -n rtacc -l app=phase-daemon --tail=20"
    echo ""
fi

echo "=== Usage ==="
echo "Deploy all:     ./deploy.sh all"
echo "Deploy NRI:     ./deploy.sh nri"
echo "Deploy Daemon:  ./deploy.sh daemon"
echo ""
echo "Undeploy:       ./undeploy.sh"
