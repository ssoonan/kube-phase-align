#!/bin/bash
# Deploy infrastructure setup for rtacc (Realtime Task Chain Container) to Kubernetes cluster
# This script handles environment setup (namespace, PV, PVC, ConfigMap, etc.)

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
NAMESPACE="rtacc"
ENABLE_PHASE_DAEMON=false

# Parse arguments
while [[ $# -gt 0 ]]; do
    case $1 in
        --phase-daemon)
            ENABLE_PHASE_DAEMON=true
            shift
            ;;
        *)
            echo "Unknown option: $1"
            echo "Usage: $0 [--phase-daemon]"
            exit 1
            ;;
    esac
done

echo "==========================================="
echo "  rtacc Kubernetes Infrastructure Setup"
echo "==========================================="
echo ""
echo "PROJECT_ROOT: $PROJECT_ROOT"
echo "Phase Daemon: $ENABLE_PHASE_DAEMON"
echo ""

# Check prerequisites
if ! command -v kubectl &> /dev/null; then
    echo "[ERROR] kubectl not found. Please install kubectl."
    exit 1
fi

# Check cluster connectivity
echo "Checking cluster connectivity..."
if ! kubectl cluster-info &> /dev/null; then
    echo "[ERROR] Could not connect to Kubernetes cluster"
    exit 1
fi

echo "[✓] Connected to cluster: $(kubectl config current-context)"
echo ""

# Step 1: Create namespace
echo "Step 1: Creating namespace '$NAMESPACE'..."
kubectl apply -f "$SCRIPT_DIR/00-namespace.yaml"
sleep 1

# Step 2: Create PV for config
echo ""
echo "Step 2: Creating PersistentVolume for config..."
echo "Note: PersistentVolume hostPath configured with PROJECT_ROOT=$PROJECT_ROOT"
export PROJECT_ROOT
envsubst < "$SCRIPT_DIR/01-config-pv.yaml" | kubectl apply -f -
sleep 1

# Step 3: Create PVC
echo ""
echo "Step 3: Creating PersistentVolumeClaim..."
kubectl apply -f "$SCRIPT_DIR/02-config-pvc.yaml"
sleep 1

# Step 4: Create ConfigMap with global env
echo ""
echo "Step 4: Creating ConfigMap with global environment..."

# Create configmap with dynamic USE_PHASE_DAEMON value
use_phase_daemon_value="0"
if [ "$ENABLE_PHASE_DAEMON" = true ]; then
    use_phase_daemon_value="1"
fi

# Create temporary configmap with substituted value
temp_configmap=$(mktemp)
sed "s/USE_PHASE_DAEMON: \\\"[01]\\\"/USE_PHASE_DAEMON: \\\"${use_phase_daemon_value}\\\"/" "$SCRIPT_DIR/03-configmap.yaml" > "$temp_configmap"
kubectl apply -f "$temp_configmap"
rm "$temp_configmap"
sleep 1

# Step 5: Create PV for logs
echo ""
echo "Step 5: Creating PersistentVolume for logs..."
echo "Note: PersistentVolume hostPath configured with PROJECT_ROOT=$PROJECT_ROOT"
export PROJECT_ROOT
envsubst < "$SCRIPT_DIR/05-logs-pv.yaml" | kubectl apply -f -
sleep 1

# Step 6: Create PVC for logs
echo ""
echo "Step 6: Creating PersistentVolumeClaim for logs..."
kubectl apply -f "$SCRIPT_DIR/06-logs-pvc.yaml"
sleep 1

# Step 7: Create logger service
echo ""
echo "Step 7: Creating logger service..."
kubectl apply -f "$SCRIPT_DIR/04-logger-service.yaml"
sleep 1

# Step 7.5: Create PV, PVC for shm, hooks
echo "Step 7: Creating PV, PVC for shm, hooks..."

# Clean up Released PVs by removing claimRef (if exists)
echo "Checking for Released PVs and cleaning up claimRef..."
for pv_name in rtacc-shm-pv nri-hooks-pv; do
    pv_status=$(kubectl get pv "$pv_name" -o jsonpath='{.status.phase}' 2>/dev/null || echo "NotFound")
    if [ "$pv_status" = "Released" ]; then
        echo "  Found Released PV: $pv_name, removing claimRef..."
        kubectl patch pv "$pv_name" -p '{"spec":{"claimRef": null}}' || true
    fi
done

kubectl apply -f "$SCRIPT_DIR/14-shm-pv.yaml"
kubectl apply -f "$SCRIPT_DIR/15-nri-hooks-pv.yaml"

# Step 8: Deploy logger
kubectl apply -f "$SCRIPT_DIR/10-logger-deployment.yaml"
sleep 2

# Step 9: Deploy Phase Daemon (if enabled)
if [ "$ENABLE_PHASE_DAEMON" = true ]; then
    echo ""
    echo "Step 9: Deploying Phase Daemon..."

    echo "  Creating Phase Daemon RBAC..."
    kubectl apply -f "$SCRIPT_DIR/07-phase-daemon-rbac.yaml"
    sleep 1

    echo "  Creating Phase Offsets ConfigMap..."
    kubectl apply -f "$SCRIPT_DIR/08-phase-daemon-configmap.yaml"
    sleep 1

    echo "  Creating Phase Daemon DaemonSet..."
    kubectl apply -f "$SCRIPT_DIR/09-phase-daemon-daemonset.yaml"
    sleep 2

    echo "  Waiting for Phase Daemon DaemonSet..."
    kubectl rollout status daemonset/phase-daemon -n "$NAMESPACE" --timeout=60s || echo "[!] DaemonSet check skipped"
fi

echo ""
echo "==========================================="
echo "  Infrastructure Setup Complete"
echo "==========================================="
echo ""
echo "Namespace and infrastructure ready."
echo "Next, run: ./deploy-pods.sh [--phase-daemon]"
echo ""
