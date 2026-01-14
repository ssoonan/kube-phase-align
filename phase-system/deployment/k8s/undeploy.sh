#!/bin/bash
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
K8S_MANIFESTS_DIR="$SCRIPT_DIR"

# Configuration
UNDEPLOY_TARGET="${1:-all}"  # all, nri, daemon

echo "=== Phase System K8s Undeployment ==="
echo "Undeploy target: $UNDEPLOY_TARGET"
echo ""

# Undeploy Phase Daemon
if [ "$UNDEPLOY_TARGET" = "all" ] || [ "$UNDEPLOY_TARGET" = "daemon" ]; then
    echo "=== Removing Phase Daemon ==="
    kubectl delete -f "$K8S_MANIFESTS_DIR/phase-daemon-deployment.yaml" --ignore-not-found=true
    echo ""
fi

# Undeploy NRI Plugin DaemonSet
if [ "$UNDEPLOY_TARGET" = "all" ] || [ "$UNDEPLOY_TARGET" = "nri" ]; then
    echo "=== Removing NRI Plugin DaemonSet ==="
    kubectl delete -f "$K8S_MANIFESTS_DIR/nri-phase-hook-daemonset.yaml" --ignore-not-found=true
    echo ""

    echo "WARNING: NRI plugins and hooks are still on host:"
    echo "  /opt/nri/hooks/libphase_hook.so"
    echo "  /opt/nri/plugins/01-nri-phase-hook"
    echo "  /opt/nri/plugins/02-nri-core-binding"
    echo ""
    echo "To remove them, run on each node:"
    echo "  sudo rm -rf /opt/nri/hooks /opt/nri/plugins"
    echo ""
fi

echo "=== Undeployment Complete ==="
echo ""
echo "=== Usage ==="
echo "Undeploy all:     ./undeploy.sh all"
echo "Undeploy NRI:     ./undeploy.sh nri"
echo "Undeploy Daemon:  ./undeploy.sh daemon"
