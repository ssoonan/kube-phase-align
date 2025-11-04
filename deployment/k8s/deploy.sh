#!/bin/bash
# Deploy rtacc (Realtime Task Chain Container) to Kubernetes cluster

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
NAMESPACE="rtacc"

echo "=========================================="
echo "  rtacc Kubernetes Deployment"
echo "=========================================="
echo ""
echo "PROJECT_ROOT: $PROJECT_ROOT"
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
kubectl apply -f "$SCRIPT_DIR/03-configmap.yaml"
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

# Step 8: Create logger deployment
echo ""
echo "Step 8: Creating logger deployment..."
kubectl apply -f "$SCRIPT_DIR/10-logger-deployment.yaml"
sleep 2

# Step 9: Create all task deployments
echo ""
echo "Step 9: Creating task deployments..."
for f in "$SCRIPT_DIR"/2{0,1,2,3,4,5,6,7,8}-*-deployment.yaml; do
    if [ -f "$f" ]; then
        echo "  Applying $(basename "$f")..."
        kubectl apply -f "$f"
    fi
done

echo ""
echo "=========================================="
echo "  Waiting for deployments to be ready"
echo "=========================================="
echo ""

TASKS=(logger detection sfm lane lidar-grabber canbus-polling localization ekf planner dasm)
TIMEOUT=120

for task in "${TASKS[@]}"; do
    echo -n "Waiting for deployment '$task'... "
    if kubectl rollout status deployment/"$task" -n "$NAMESPACE" --timeout="${TIMEOUT}s" 2>/dev/null; then
        echo "[✓]"
    else
        echo "[✗] (timeout or failed)"
    fi
done

echo ""
echo "=========================================="
echo "  Deployment Status"
echo "=========================================="
echo ""

echo "Namespace:"
kubectl get namespace "$NAMESPACE"

echo ""
echo "Services:"
kubectl get services -n "$NAMESPACE"

echo ""
echo "Deployments:"
kubectl get deployments -n "$NAMESPACE"

echo ""
echo "Pods:"
kubectl get pods -n "$NAMESPACE" -o wide

echo ""
echo "=========================================="
echo "  Setup Complete"
echo "=========================================="
echo ""
echo "Useful commands:"
echo ""
echo "  Monitor pods:"
echo "    kubectl get pods -n $NAMESPACE -w"
echo ""
echo "  View logs:"
echo "    kubectl logs -n $NAMESPACE logger-<pod-id>"
echo ""
echo "  Describe pod (troubleshooting):"
echo "    kubectl describe pod -n $NAMESPACE <pod-name>"
echo ""
echo "  Undeploy:"
echo "    ./undeploy.sh"
echo ""
