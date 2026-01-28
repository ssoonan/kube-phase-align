#!/bin/bash
# Deploy rtacc (Realtime Task Chain Container) to Kubernetes cluster

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
NAMESPACE="rtacc"
ENABLE_PHASE_DAEMON=false

# Core assignments
declare -A CORE_ASSIGNMENTS=(
    [logger]="0"
    [20-detection-deployment.yaml]="2"
    [21-sfm-deployment.yaml]="3"
    [22-lane-deployment.yaml]="4"
    [23-lidar-grabber-deployment.yaml]="5"
    [24-canbus-polling-deployment.yaml]="6"
    [25-localization-deployment.yaml]="7"
    [26-ekf-deployment.yaml]="8"
    [27-planner-deployment.yaml]="9"
    [28-dasm-deployment.yaml]="10"
)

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

echo "=========================================="
echo "  rtacc Kubernetes Deployment"
echo "=========================================="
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
sed "s/USE_PHASE_DAEMON: \"[01]\"/USE_PHASE_DAEMON: \"${use_phase_daemon_value}\"/" "$SCRIPT_DIR/03-configmap.yaml" > "$temp_configmap"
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

# Step 7.5: Deploy Phase Daemon (if enabled)
if [ "$ENABLE_PHASE_DAEMON" = true ]; then
    echo ""
    echo "Step 7.5: Deploying Phase Daemon..."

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

# Step 8: Create logger deployment with core-id annotation
echo ""
echo "Step 8: Creating logger deployment..."

# Add core-id annotation to logger deployment
logger_core="${CORE_ASSIGNMENTS[logger]}"
temp_logger_yaml=$(mktemp)
sed '/^  template:$/,/^  [^ ]/ {
    /^    metadata:$/ a\      annotations:\n        core-id: "'"$logger_core"'"
}' "$SCRIPT_DIR/10-logger-deployment.yaml" > "$temp_logger_yaml"

kubectl apply -f "$temp_logger_yaml"
rm "$temp_logger_yaml"
sleep 2

# Step 9: Create all task deployments with core-id annotations
echo ""
echo "Step 9: Creating task deployments..."

# Create temporary combined YAML file
combined_yaml=$(mktemp)
> "$combined_yaml"  # Empty the file

# Process all YAML files and combine them
for yaml_file in "$SCRIPT_DIR"/2{0,1,2,3,4,5,6,7,8}-*-deployment.yaml; do
    if [ -f "$yaml_file" ]; then
        filename=$(basename "$yaml_file")
        core="${CORE_ASSIGNMENTS[$filename]}"

        echo "  Processing $filename with core $core..."

        if [ -z "$core" ]; then
            echo "    Warning: No core assignment for $filename, using default"
            cat "$yaml_file" >> "$combined_yaml"
        else
            # Add core-id annotation to template.metadata using sed
            sed '/^  template:$/,/^  [^ ]/ {
                /^    metadata:$/ a\      annotations:\n        core-id: "'"$core"'"
            }' "$yaml_file" >> "$combined_yaml"
        fi
        # Add YAML separator between documents
        echo "---" >> "$combined_yaml"
    fi
done

# Apply all at once
echo "  Applying all task deployments at once..."
kubectl apply -f "$combined_yaml"
rm "$combined_yaml"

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

if [ "$ENABLE_PHASE_DAEMON" = true ]; then
    echo ""
    echo "DaemonSets:"
    kubectl get daemonsets -n "$NAMESPACE"
fi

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
