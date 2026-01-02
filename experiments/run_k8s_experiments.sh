#!/bin/bash

# =========================================
# K8s Experiment Runner
# =========================================
# Phase Daemon Integration:
#   - Phase daemon is ALWAYS deployed
#   - --in-phase: Install NRI plugin + set all phase offsets to 0
#   - Default:    NO NRI plugin (phase daemon runs but cannot communicate with tasks)
#
# Supports two scenarios:
#   1. Quick Deployment: Deploy all tasks at once, run, delete tasks only
#   2. K3s Cluster Restart: Full cluster restart between each run
#
# Usage: sudo ./experiments/run_k8s_experiments.sh --scenario 1 --nums 10
#        sudo ./experiments/run_k8s_experiments.sh --scenario 1 --nums 10 --in-phase
#        sudo ./experiments/run_k8s_experiments.sh --scenario 1,2 --nums 10
#
# Arguments:
#   --scenario SCENARIOS    Comma-separated scenario numbers (1, 2, or 1,2) [required]
#   --nums NUM_RUNS         Number of experiment runs per scenario (default: 10)
#   --in-phase              Install NRI plugin & set all phase offsets to 0 (optional)

set -e

# =========================================
# Configuration
# =========================================


# Base directory
BASE_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
K8S_DIR="$BASE_DIR/deployment/k8s"
PHASE_SYSTEM_DIR="$BASE_DIR/phase-system"
PHASE_HOOKS_DIR="$PHASE_SYSTEM_DIR/hooks"
EXPERIMENTS_BASE_DIR="$BASE_DIR/experiments"
HOST_LOGS_DIR="$BASE_DIR/logs/k8s"
NAMESPACE="rtacc"

# Experiment-specific directory (will be set in main())
EXPERIMENTS_DIR=""

# Default values
SCENARIOS=""
NUM_RUNS=10
EXEC_TIME=30
ENABLE_PHASE_DAEMON=true
IN_PHASE=false
INSTALL_NRI_PLUGIN=false

# Core assignments
declare -A CORE_ASSIGNMENTS=(
    ["logger"]="0"
    ["20-detection-deployment.yaml"]="2"
    ["21-sfm-deployment.yaml"]="3"
    ["22-lane-deployment.yaml"]="4"
    ["23-lidar-grabber-deployment.yaml"]="5"
    ["24-canbus-polling-deployment.yaml"]="6"
    ["25-localization-deployment.yaml"]="7"
    ["26-ekf-deployment.yaml"]="8"
    ["27-planner-deployment.yaml"]="9"
    ["28-dasm-deployment.yaml"]="10"
)

# =========================================
# Helper Functions
# =========================================

print_usage() {
    cat << EOF
Usage: sudo $0 --scenario <scenarios> --nums <num_runs> [--in-phase]

Arguments:
  --scenario SCENARIOS    Comma-separated scenario numbers (1, 2, or 1,2) [required]
  --nums NUM_RUNS         Number of experiment runs per scenario (default: 10)
  --in-phase              Install NRI plugin & set all phase offsets to 0 (optional)

Behavior:
  - Default (no options): Deploy phase daemon WITHOUT NRI plugin (no communication)
  - --in-phase:          Deploy phase daemon WITH NRI plugin + set phase offsets to 0

Examples:
  sudo $0 --scenario 1 --nums 10
  sudo $0 --scenario 2 --nums 5
  sudo $0 --scenario 1,2 --nums 20
  sudo $0 --scenario 1 --nums 10 --in-phase

Scenarios:
  1: Quick Deployment - Deploy all tasks once per run
  2: K3s Cluster Restart - Full cluster restart between runs
EOF
    exit 1
}

log_info() {
    echo "[INFO] $@"
}

log_warn() {
    echo "[WARN] $@" >&2
}

log_error() {
    echo "[ERROR] $@" >&2
}

log_success() {
    echo "[✓] $@"
}

# =========================================
# Parse Arguments
# =========================================

while [[ $# -gt 0 ]]; do
    case $1 in
        --scenario)
            SCENARIOS="$2"
            shift 2
            ;;
        --nums)
            NUM_RUNS="$2"
            shift 2
            ;;
        --in-phase)
            IN_PHASE=true
            INSTALL_NRI_PLUGIN=true
            shift
            ;;
        *)
            log_error "Unknown option: $1"
            print_usage
            ;;
    esac
done

if [ -z "$SCENARIOS" ]; then
    log_error "Missing required argument: --scenario"
    print_usage
fi

# Validate scenarios
for scenario in $(echo "$SCENARIOS" | tr ',' ' '); do
    if [[ ! "$scenario" =~ ^[12]$ ]]; then
        log_error "Invalid scenario: $scenario (must be 1 or 2)"
        exit 1
    fi
done

# =========================================
# NRI Plugin Management Functions
# =========================================

# NRI plugin binary path (pre-built)
NRI_PLUGIN_SOURCE="$PHASE_HOOKS_DIR/01-nri-phase-hook"
NRI_PLUGIN_DEST="/opt/nri/plugins/01-nri-phase-hook"

build_nri_plugin() {
    log_info "Building NRI phase hook plugin..."

    # Check if phase-system directory exists
    if [ ! -d "$PHASE_HOOKS_DIR" ]; then
        log_error "Phase hooks directory not found: $PHASE_HOOKS_DIR"
        return 1
    fi

    # Change to phase-system/hooks directory
    pushd "$PHASE_HOOKS_DIR" > /dev/null

    # Build NRI plugin
    log_info "Building NRI plugin binary..."
    if ! go build -o 01-nri-phase-hook main.go; then
        log_error "Failed to build NRI plugin"
        popd > /dev/null
        return 1
    fi

    popd > /dev/null
    log_success "NRI plugin built at $NRI_PLUGIN_SOURCE"
    return 0
}

install_nri_plugin() {
    log_info "Installing NRI plugin to /opt/nri/plugins/..."

    # Check if source binary exists
    if [ ! -f "$NRI_PLUGIN_SOURCE" ]; then
        log_error "NRI plugin binary not found at $NRI_PLUGIN_SOURCE"
        log_info "Building NRI plugin first..."
        if ! build_nri_plugin; then
            return 1
        fi
    fi

    # Create directory and copy binary
    sudo mkdir -p /opt/nri/plugins

    # Stop services
    log_info "Stopping k3s and containerd services..."
    sudo systemctl stop k3s || true
    sudo systemctl stop containerd || true

    # Copy binary
    sudo cp "$NRI_PLUGIN_SOURCE" "$NRI_PLUGIN_DEST"
    sudo chmod 755 "$NRI_PLUGIN_DEST"

    # Restart services
    log_info "Restarting k3s and containerd services..."
    sudo systemctl start containerd || true
    sudo systemctl start k3s || true

    sleep 5  # Wait for services to stabilize

    log_success "NRI plugin installed at $NRI_PLUGIN_DEST"
    return 0
}

delete_nri_plugin() {
    log_info "Deleting NRI phase hook plugin..."

    # Stop services
    log_info "Stopping k3s and containerd services..."
    sudo systemctl stop k3s || true
    sudo systemctl stop containerd || true

    # Remove binary
    if [ -f "$NRI_PLUGIN_DEST" ]; then
        sudo rm -f "$NRI_PLUGIN_DEST"
        log_success "NRI plugin deleted from $NRI_PLUGIN_DEST"
    else
        log_warn "NRI plugin not found at $NRI_PLUGIN_DEST"
    fi

    # Restart services
    log_info "Restarting k3s and containerd services..."
    sudo systemctl start containerd || true
    sudo systemctl start k3s || true

    sleep 5  # Wait for services to stabilize

    return 0
}

# =========================================
# Cleanup Handler
# =========================================

cleanup() {
    echo ""
    log_info "Cleanup signal received. Cleaning up..."

    # Delete deployments 20-28
    log_info "Deleting task deployments..."
    for i in {20..28}; do
        kubectl delete deployment -n $NAMESPACE --all --ignore-not-found=true 2>/dev/null || true
    done

    # Delete logger
    kubectl delete deployment logger -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true

    # Delete phase-daemon resources (always deployed)
    log_info "Deleting Phase Daemon resources..."
    kubectl delete daemonset phase-daemon -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true
    kubectl delete configmap phase-offsets -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true
    kubectl delete -f "$K8S_DIR/07-phase-daemon-rbac.yaml" --ignore-not-found=true 2>/dev/null || true

    # Delete services
    kubectl delete service -n $NAMESPACE --all --ignore-not-found=true 2>/dev/null || true

    # Delete configmap (our specific configmap)
    kubectl delete configmap global-env -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true

    # Delete PVCs (our specific ones)
    kubectl delete pvc rtacc-config-pvc -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true
    kubectl delete pvc rtacc-logs-pvc -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true
    kubectl delete pvc rtacc-shm-pvc -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true
    kubectl delete pvc nri-hooks-pvc -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true

    # Delete PVs (our specific ones)
    kubectl delete pv rtacc-config-pv --ignore-not-found=true 2>/dev/null || true
    kubectl delete pv rtacc-logs-pv --ignore-not-found=true 2>/dev/null || true
    kubectl delete pv rtacc-shm-pv --ignore-not-found=true 2>/dev/null || true
    kubectl delete pv nri-hooks-pv --ignore-not-found=true 2>/dev/null || true

    # Delete namespace
    log_info "Deleting namespace..."
    kubectl delete namespace $NAMESPACE --ignore-not-found=true 2>/dev/null || true

    log_success "Cleanup complete"
    exit 1
}

trap cleanup SIGINT SIGTERM

# =========================================
# Core K8s Operations
# =========================================

setup_infrastructure() {
    log_info "Setting up K8s infrastructure..."

    # Handle NRI plugin based on options
    if [ "$INSTALL_NRI_PLUGIN" = true ]; then
        log_info "Installing NRI plugin (--in-phase mode)..."
        if ! install_nri_plugin; then
            log_error "Failed to install NRI plugin"
            return 1
        fi
    else
        log_info "Removing NRI plugin (phase daemon will NOT communicate)..."
        delete_nri_plugin || true
    fi

    sleep 2

    # Create namespace
    kubectl apply -f "$K8S_DIR/00-namespace.yaml"
    sleep 1

    # Create PVs and PVCs for config
    export PROJECT_ROOT="$BASE_DIR"
    envsubst < "$K8S_DIR/01-config-pv.yaml" | kubectl apply -f -
    sleep 1
    kubectl apply -f "$K8S_DIR/02-config-pvc.yaml"
    sleep 1

    kubectl apply -f "$K8S_DIR/14-shm-pv.yaml"
    kubectl apply -f "$K8S_DIR/15-nri-hooks-pv.yaml"

    # Create configmap with dynamic USE_PHASE_DAEMON value
    local use_phase_daemon_value="1"

    # Create temporary configmap with substituted value
    local temp_configmap=$(mktemp)
    sed "s/USE_PHASE_DAEMON: \"[01]\"/USE_PHASE_DAEMON: \"${use_phase_daemon_value}\"/" "$K8S_DIR/03-configmap.yaml" > "$temp_configmap"
    kubectl apply -f "$temp_configmap"
    rm "$temp_configmap"
    sleep 1

    # Create PVs and PVCs for logs
    envsubst < "$K8S_DIR/05-logs-pv.yaml" | kubectl apply -f -
    sleep 1
    kubectl apply -f "$K8S_DIR/06-logs-pvc.yaml"
    sleep 1

    # Create logger service
    kubectl apply -f "$K8S_DIR/04-logger-service.yaml"
    sleep 1

    deploy_phase_daemon

    log_success "Infrastructure setup complete"
}

deploy_phase_daemon() {
    log_info "Deploying Phase Daemon..."

    # 1. Deploy RBAC (ServiceAccount + ClusterRole + ClusterRoleBinding)
    log_info "Deploying Phase Daemon RBAC..."
    kubectl apply -f "$K8S_DIR/07-phase-daemon-rbac.yaml"
    sleep 1

    # 2. Deploy ConfigMap
    log_info "Deploying Phase Offsets ConfigMap..."

    if [ "$IN_PHASE" = true ]; then
        log_info "IN_PHASE mode enabled - Setting all phase offsets to 0..."

        # Create temporary ConfigMap with all phase offsets set to 0
        local temp_configmap=$(mktemp)
        sed 's/^\([[:space:]]*[a-z-]*\.phase:[[:space:]]*\)"[0-9]*"/\1"0"/' \
            "$K8S_DIR/08-phase-daemon-configmap.yaml" > "$temp_configmap"

        kubectl apply -f "$temp_configmap"
        rm "$temp_configmap"

        log_success "Phase offsets set to 0 (in-phase mode)"
    else
        kubectl apply -f "$K8S_DIR/08-phase-daemon-configmap.yaml"
        log_success "Phase offsets deployed with calculated values"
    fi

    sleep 2

    # 3. Deploy DaemonSet
    log_info "Deploying Phase Daemon DaemonSet..."
    kubectl apply -f "$K8S_DIR/09-phase-daemon-daemonset.yaml"
    sleep 3

    # 4. Wait for DaemonSet to be ready
    log_info "Waiting for Phase Daemon DaemonSet to be ready..."
    kubectl rollout status daemonset/phase-daemon -n $NAMESPACE --timeout=60s || {
        log_warn "DaemonSet rollout status check failed, checking pod status..."
        kubectl get pods -n $NAMESPACE -l app=phase-daemon
    }

    log_success "Phase Daemon deployed"
}

deploy_logger() {
    log_info "Deploying logger..."

    local logger_core="${CORE_ASSIGNMENTS[logger]}"
    local temp_yaml=$(mktemp)

    # Add core-id annotation to template.metadata using sed
    # Insert annotations after "metadata:" line in template section
    sed '/^  template:$/,/^  [^ ]/ {
        /^    metadata:$/ a\      annotations:\n        core-id: "'$logger_core'"
    }' "$K8S_DIR/10-logger-deployment.yaml" > "$temp_yaml"

    kubectl apply -f "$temp_yaml"
    rm "$temp_yaml"

    sleep 2
    log_success "Logger deployed"
}

deploy_tasks() {
    log_info "Deploying task deployments (20-28)..."

    # Create temporary combined YAML file
    local combined_yaml=$(mktemp)
    > "$combined_yaml"  # Empty the file

    # Process all YAML files and combine them
    for yaml_file in "$K8S_DIR"/{20,21,22,23,24,25,26,27,28}-*.yaml; do
        if [ -f "$yaml_file" ]; then
            local filename=$(basename "$yaml_file")
            local core="${CORE_ASSIGNMENTS[$filename]}"

            log_info "Processing $filename with core $core..."

            if [ -z "$core" ]; then
                log_warn "No core assignment for $filename, using default"
                cat "$yaml_file" >> "$combined_yaml"
            else
                # Add core-id annotation to template.metadata using sed
                sed '/^  template:$/,/^  [^ ]/ {
                    /^    metadata:$/ a\      annotations:\n        core-id: "'$core'"
                }' "$yaml_file" >> "$combined_yaml"
            fi
            # Add YAML separator between documents
            echo "---" >> "$combined_yaml"
        fi
    done

    # Apply all at once
    log_info "Applying all task deployments at once..."
    kubectl apply -f "$combined_yaml"
    rm "$combined_yaml"

    sleep 2
    log_success "Task deployments applied"
}

delete_task_deployments() {
    log_info "Deleting task deployments (20-28)..."

    for i in {20..28}; do
        kubectl delete deployment -n $NAMESPACE --all --ignore-not-found=true 2>/dev/null || true
    done

    sleep 2
    log_success "Task deployments deleted"
}

wait_for_pods() {
    local expected_count=$1
    local timeout=${2:-120}
    local elapsed=0

    log_info "Waiting for $expected_count pods to be ready (timeout: ${timeout}s)..."

    while [ $elapsed -lt $timeout ]; do
        local ready_count=$(kubectl get pods -n $NAMESPACE --field-selector=status.phase=Running 2>/dev/null | grep -v NAME | wc -l || echo 0)

        if [ "$ready_count" -ge "$expected_count" ]; then
            log_success "All $ready_count pods are ready"
            sleep 3  # Additional wait for initialization
            return 0
        fi

        sleep 2
        elapsed=$((elapsed + 2))
        echo -n "."
    done

    echo ""
    log_error "Timeout waiting for pods. Current status:"
    kubectl get pods -n $NAMESPACE || true
    return 1
}

collect_logs() {
    local run_number=$1
    local scenario=$2
    local result_dir="$EXPERIMENTS_DIR/scenario${scenario}_run_${run_number}"

    log_info "Collecting logs for scenario $scenario, run $run_number..."
    mkdir -p "$result_dir"

    # Copy logs
    if [ -d "$HOST_LOGS_DIR" ] && [ -n "$(ls -A "$HOST_LOGS_DIR" 2>/dev/null)" ]; then
        cp -r "$HOST_LOGS_DIR"/* "$result_dir/" 2>/dev/null || true
        local copied_count=$(find "$result_dir" -type f 2>/dev/null | wc -l)
        log_success "Copied $copied_count files to $result_dir"
    else
        log_warn "No logs found in $HOST_LOGS_DIR"
    fi

    # Save pod status
    kubectl get pods -n $NAMESPACE -o wide > "$result_dir/pod_status.txt" 2>&1 || true

    # Save events
    kubectl get events -n $NAMESPACE --sort-by='.lastTimestamp' > "$result_dir/k8s_events.txt" 2>&1 || true
}

clear_logs() {
    log_info "Clearing logs directory..."
    rm -rf "$HOST_LOGS_DIR"/* 2>/dev/null || true
    rm -rf /dev/shm/rtacc/* 2>/dev/null || true
    log_success "Logs cleared"
}

# =========================================
# Scenario 1: Quick Deployment
# =========================================

run_scenario_1() {
    log_info "========================================"
    log_info "Scenario 1: Quick Deployment"
    log_info "========================================"

    # Setup infrastructure (includes phase-daemon deployment)
    setup_infrastructure

    local success_count=0
    local failed_count=0

    for run in $(seq 1 $NUM_RUNS); do
        log_info "========================================"
        log_info "Scenario 1 - Run $run/$NUM_RUNS"
        log_info "========================================"

        clear_logs

        # Deploy logger first
        log_info "Deploying logger..."
        deploy_logger

        # Wait for logger to be ready
        if ! wait_for_pods 1 60; then
            log_error "Logger failed to start"
            failed_count=$((failed_count + 1))
            continue
        fi

        # Deploy tasks
        deploy_tasks

        # Wait for pods (logger + 9 tasks = 10 pods)
        if ! wait_for_pods 10 120; then
            log_error "Failed to start pods in run $run"
            failed_count=$((failed_count + 1))
            continue
        fi

        # Show deployed pods
        log_info "Currently running pods:"
        kubectl get pods -n $NAMESPACE -o wide

        # Run experiment
        log_info "Running experiment for ${EXEC_TIME}s..."
        sleep "$EXEC_TIME"

        # Collect logs
        collect_logs "$run" "1"

        # Delete all deployments (including logger) for clean slate next run
        log_info "Cleaning up all deployments for next run..."
        kubectl delete deployment -n $NAMESPACE --all --ignore-not-found=true 2>/dev/null || true
        sleep 2

        success_count=$((success_count + 1))
        log_success "Run $run/$NUM_RUNS completed"
    done

    # Summary
    log_info "========================================"
    log_info "Scenario 1 Summary"
    log_info "========================================"
    log_info "Total runs: $NUM_RUNS"
    log_info "Successful: $success_count"
    log_info "Failed: $failed_count"
    log_info "Results in: $EXPERIMENTS_DIR/scenario1_run_*"

    return 0
}

# =========================================
# Scenario 2: K3s Cluster Restart
# =========================================

restart_k3s_cluster() {
    log_info "Restarting K3s cluster..."

    # Kill cluster
    if [ -f "/usr/local/bin/k3s-killall.sh" ]; then
        /usr/local/bin/k3s-killall.sh
        log_success "K3s processes killed"
    else
        log_error "/usr/local/bin/k3s-killall.sh not found"
        return 1
    fi

    sleep 5

    # Start service
    log_info "Starting K3s service..."
    sudo systemctl start k3s

    # Wait for K3s to be ready
    local max_wait=120
    local elapsed=0

    while [ $elapsed -lt $max_wait ]; do
        if systemctl is-active --quiet k3s && kubectl cluster-info &>/dev/null; then
            log_success "K3s is ready"
            sleep 10  # Additional stabilization
            return 0
        fi

        sleep 2
        elapsed=$((elapsed + 2))
        echo -n "."
    done

    echo ""
    log_error "Timeout waiting for K3s to be ready"
    return 1
}

run_scenario_2() {
    log_info "========================================"
    log_info "Scenario 2: K3s Cluster Restart"
    log_info "========================================"

    # Check if infrastructure already exists
    local namespace_exists=$(kubectl get namespace $NAMESPACE 2>/dev/null || echo "")

    # Setup infrastructure if needed (includes phase-daemon deployment)
    if [ -z "$namespace_exists" ]; then
        log_info "Setting up infrastructure..."
        setup_infrastructure
    else
        log_info "Infrastructure already exists, skipping setup..."
    fi

    # Warmup: Deploy everything once
    log_info "Warmup: Initial deployment..."
    deploy_logger

    # Wait for logger to be ready
    if ! wait_for_pods 1 60; then
        log_error "Logger failed to start during warmup"
        return 1
    fi

    deploy_tasks

    if ! wait_for_pods 10 120; then
        log_error "Warmup failed"
        return 1
    fi

    log_success "Warmup complete - pod placement verified"
    log_info "Currently deployed pods:"
    kubectl get pods -n $NAMESPACE -o wide

    local success_count=0
    local failed_count=0

    for run in $(seq 1 $NUM_RUNS); do
        log_info "========================================"
        log_info "Scenario 2 - Run $run/$NUM_RUNS"
        log_info "========================================"

        # Restart cluster
        if ! restart_k3s_cluster; then
            log_error "Cluster restart failed in run $run"
            failed_count=$((failed_count + 1))
            continue
        fi

        # Clear logs after cluster restart (before pod recovery)
        log_info "Clearing logs after cluster restart..."
        clear_logs

        # Wait for pods to recover (K8s auto-redeploys)
        if ! wait_for_pods 10 120; then
            log_error "Pods failed to recover in run $run"
            failed_count=$((failed_count + 1))
            continue
        fi

        # Delete logger deployment and redeploy it with fresh volume mounts
        log_info "Redeploying logger for fresh volume mounts..."
        kubectl delete deployment logger -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true
        sleep 2

        # Redeploy logger
        deploy_logger

        # Wait for logger to be ready
        if ! wait_for_pods 1 60; then
            log_error "Logger failed to restart in run $run"
            failed_count=$((failed_count + 1))
            continue
        fi

        # Show deployed pods
        log_info "All pods ready after logger redeploy:"
        kubectl get pods -n $NAMESPACE -o wide

        # Run experiment
        log_info "Running experiment for ${EXEC_TIME}s..."
        sleep "$EXEC_TIME"

        # Collect logs
        collect_logs "$run" "2"

        success_count=$((success_count + 1))
        log_success "Run $run/$NUM_RUNS completed"
    done

    # Summary
    log_info "========================================"
    log_info "Scenario 2 Summary"
    log_info "========================================"
    log_info "Total runs: $NUM_RUNS"
    log_info "Successful: $success_count"
    log_info "Failed: $failed_count"
    log_info "Results in: $EXPERIMENTS_DIR/scenario2_run_*"

    return 0
}

# =========================================
# Main Execution
# =========================================

main() {
    # Create experiment-specific directory with timestamp
    local timestamp=$(date +"%Y%m%d_%H%M%S")
    local experiment_name="experiment_${timestamp}"

    # Add suffix based on options
    if [ "$IN_PHASE" = true ]; then
        experiment_name="${experiment_name}_phase-daemon_with-nri_in-phase"
    else
        experiment_name="${experiment_name}_phase-daemon_no-nri"
    fi

    EXPERIMENTS_DIR="$EXPERIMENTS_BASE_DIR/$experiment_name"

    log_info "========================================"
    log_info "K8s Experiment Runner"
    log_info "========================================"
    log_info "Scenarios: $SCENARIOS"
    log_info "Runs per scenario: $NUM_RUNS"
    log_info "Execution time per run: ${EXEC_TIME}s"
    log_info "Phase Daemon: Enabled (Always)"
    log_info "NRI Plugin: $( [ "$INSTALL_NRI_PLUGIN" = true ] && echo "Installed" || echo "Not Installed" )"
    log_info "In-Phase Mode: $IN_PHASE"
    log_info "Results directory: $EXPERIMENTS_DIR"
    log_info "========================================"
    echo ""

    # Prepare directories
    mkdir -p "$EXPERIMENTS_DIR"
    mkdir -p "$HOST_LOGS_DIR"

    local overall_success=0
    local overall_failed=0

    # Run scenarios
    for scenario in $(echo "$SCENARIOS" | tr ',' ' '); do
        case $scenario in
            1)
                if run_scenario_1; then
                    overall_success=$((overall_success + 1))
                else
                    overall_failed=$((overall_failed + 1))
                fi
                echo ""
                ;;
            2)
                if run_scenario_2; then
                    overall_success=$((overall_success + 1))
                else
                    overall_failed=$((overall_failed + 1))
                fi
                echo ""
                ;;
        esac
    done

    # Final cleanup
    log_info "========================================"
    log_info "Final Cleanup"
    log_info "========================================"

    delete_task_deployments
    kubectl delete deployment logger -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true

    # Delete phase-daemon resources (always deployed)
    log_info "Cleaning up Phase Daemon resources..."
    kubectl delete daemonset phase-daemon -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true
    kubectl delete configmap phase-offsets -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true
    kubectl delete -f "$K8S_DIR/07-phase-daemon-rbac.yaml" --ignore-not-found=true 2>/dev/null || true

    kubectl delete configmap global-env -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true
    kubectl delete pvc rtacc-config-pvc -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true
    kubectl delete pvc rtacc-logs-pvc -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true
    kubectl delete pv rtacc-config-pv --ignore-not-found=true 2>/dev/null || true
    kubectl delete pv rtacc-logs-pv --ignore-not-found=true 2>/dev/null || true
    kubectl delete namespace $NAMESPACE --ignore-not-found=true 2>/dev/null || true

    log_success "All resources cleaned up"

    # Final summary
    echo ""
    log_info "========================================"
    log_info "All Experiments Completed"
    log_info "========================================"
    log_info "Results directory: $EXPERIMENTS_DIR"
    echo ""

    # List result directories
    log_info "Result directories:"
    find "$EXPERIMENTS_DIR" -maxdepth 1 -type d -name "scenario*_run_*" | sort | head -20

    if [ $(find "$EXPERIMENTS_DIR" -maxdepth 1 -type d -name "scenario*_run_*" | wc -l) -gt 20 ]; then
        log_info "... and more (total $(find "$EXPERIMENTS_DIR" -maxdepth 1 -type d -name "scenario*_run_*" | wc -l) runs)"
    fi

    echo ""
    log_info "========================================"
    log_info "Experiment Summary"
    log_info "========================================"
    log_info "Experiment directory: $EXPERIMENTS_DIR"
    log_info "Total scenario runs: $(find "$EXPERIMENTS_DIR" -maxdepth 1 -type d -name "scenario*_run_*" 2>/dev/null | wc -l)"
    echo ""
    log_success "Experiment execution completed"
}

main "$@"
exit 0
