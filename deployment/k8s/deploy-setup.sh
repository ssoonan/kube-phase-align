#!/bin/bash
# Deploy infrastructure setup for rtacc (Realtime Task Chain Container) to Kubernetes cluster
# This script handles environment setup (namespace, PV, PVC, ConfigMap, etc.)

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
NAMESPACE="rtacc"
ENABLE_PHASE_DAEMON=true   # Default: Phase Daemon enabled
ENABLE_NRI_PLUGIN=true     # Default: NRI plugin enabled

# Parse arguments
while [[ $# -gt 0 ]]; do
    case $1 in
        --enable-phase-daemon)
            ENABLE_PHASE_DAEMON=true
            shift
            ;;
        --disable-phase-daemon)
            ENABLE_PHASE_DAEMON=false
            shift
            ;;
        --enable-nri)
            ENABLE_NRI_PLUGIN=true
            shift
            ;;
        --disable-nri)
            ENABLE_NRI_PLUGIN=false
            shift
            ;;
        --help|-h)
            echo "Usage: $0 [OPTIONS]"
            echo ""
            echo "Options:"
            echo "  --enable-phase-daemon   Enable Phase Daemon deployment (default)"
            echo "  --disable-phase-daemon  Disable Phase Daemon deployment"
            echo "  --enable-nri            Enable NRI Plugin deployment (default)"
            echo "  --disable-nri           Disable NRI Plugin deployment"
            echo "  --help, -h              Show this help message"
            echo ""
            echo "Examples:"
            echo "  $0                                           # Default: Phase Daemon + NRI enabled"
            echo "  $0 --disable-nri                            # Phase Daemon enabled, NRI disabled"
            echo "  $0 --disable-phase-daemon                   # Phase Daemon disabled, NRI enabled"
            echo "  $0 --disable-phase-daemon --disable-nri     # Both disabled"
            exit 0
            ;;
        *)
            echo "[ERROR] Unknown option: $1"
            echo "Use $0 --help for usage information"
            exit 1
            ;;
    esac
done

echo "==========================================="
echo "  rtacc Kubernetes Infrastructure Setup"
echo "==========================================="
echo ""
echo "PROJECT_ROOT: $PROJECT_ROOT"
echo "Phase Daemon: $( [ "$ENABLE_PHASE_DAEMON" = true ] && echo "enabled" || echo "disabled" )"
echo "NRI Plugin: $( [ "$ENABLE_NRI_PLUGIN" = true ] && echo "enabled" || echo "disabled" )"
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
perl -pe 's/\$PROJECT_ROOT/$ENV{PROJECT_ROOT}/g' "$SCRIPT_DIR/01-config-pv.yaml" | kubectl apply -f -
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
perl -pe 's/\$PROJECT_ROOT/$ENV{PROJECT_ROOT}/g' "$SCRIPT_DIR/05-logs-pv.yaml" | kubectl apply -f -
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

# Step 7.5: Create PV for shm
echo ""
echo "Step 7.5: Creating PV for shm..."

# Clean up Released PVs by removing claimRef (if exists)
echo "Checking for Released PVs and cleaning up claimRef..."
for pv_name in rtacc-shm-pv nri-hooks-pv; do
    pv_status=$(kubectl get pv "$pv_name" -o jsonpath='{.status.phase}' 2>/dev/null || echo "NotFound")
    if [ "$pv_status" = "Released" ]; then
        echo "  Found Released PV: $pv_name, removing claimRef..."
        kubectl patch pv "$pv_name" -p '{"spec":{"claimRef": null}}' || true
    fi
done

kubectl apply -f "$SCRIPT_DIR/11-shm-pv.yaml"

# Step 8: Deploy or delete NRI Plugin
if [ "$ENABLE_NRI_PLUGIN" = true ]; then
    echo ""
    echo "Step 8: Deploying NRI Plugin..."
    kubectl apply -f "$SCRIPT_DIR/12-nri-phase-hook-configmap.yaml"
    kubectl apply -f "$SCRIPT_DIR/13-nri-phase-hook-daemonset.yaml"
    sleep 1
    echo "[✓] NRI Plugin DaemonSet deployed"
else
    echo ""
    echo "Step 8: Deleting NRI Plugin (--disable-nri)..."
    kubectl delete daemonset nri-phase-hook -n "$NAMESPACE" --ignore-not-found=true 2>/dev/null || true
    kubectl delete pv nri-hooks-pv --ignore-not-found=true 2>/dev/null || true
    kubectl delete pvc nri-hooks-pvc -n "$NAMESPACE" --ignore-not-found=true 2>/dev/null || true
    sleep 1
    echo "[✓] NRI Plugin deleted"
fi

# Step 9: Deploy logger
echo ""
echo "Step 9: Deploying logger..."
kubectl apply -f "$SCRIPT_DIR/10-logger-deployment.yaml"
sleep 2

# Step 10: Deploy or delete Phase Daemon
if [ "$ENABLE_PHASE_DAEMON" = true ]; then
    echo ""
    echo "Step 10: Deploying Phase Daemon..."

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
else
    echo ""
    echo "Step 10: Deleting Phase Daemon (--disable-phase-daemon)..."

    echo "  Deleting Phase Daemon DaemonSet..."
    kubectl delete daemonset phase-daemon -n "$NAMESPACE" --ignore-not-found=true 2>/dev/null || true
    sleep 1

    echo "  Deleting Phase Offsets ConfigMap..."
    kubectl delete configmap phase-offsets -n "$NAMESPACE" --ignore-not-found=true 2>/dev/null || true
    sleep 1

    echo "  Deleting Phase Daemon RBAC..."
    kubectl delete serviceaccount phase-daemon -n "$NAMESPACE" --ignore-not-found=true 2>/dev/null || true
    kubectl delete clusterrole phase-daemon-reader --ignore-not-found=true 2>/dev/null || true
    kubectl delete clusterrolebinding phase-daemon-reader-binding --ignore-not-found=true 2>/dev/null || true
    sleep 1

    echo "[✓] Phase Daemon deleted"
fi

echo ""
echo "==========================================="
echo "  Infrastructure Setup Complete"
echo "==========================================="
echo ""
echo "Namespace and infrastructure ready."
if [ "$ENABLE_PHASE_DAEMON" = true ]; then
    echo "Phase Daemon: deployed"
else
    echo "Phase Daemon: disabled"
fi
if [ "$ENABLE_NRI_PLUGIN" = true ]; then
    echo "NRI Plugin: deployed"
else
    echo "NRI Plugin: disabled"
fi
echo "Next, run: ./deploy-pods.sh"
echo ""
