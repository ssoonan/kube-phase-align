#!/bin/bash

# =========================================
# K8s Experiment Runner
# =========================================
# 3 Experiment Modes:
#   1. vanilla:  NRI plugin OFF, phase daemon OFF
#   2. in-phase: NRI plugin ON, phase daemon ON with zero offsets
#   3. phase:    NRI plugin ON, phase daemon ON with calculated offsets (default)
#
# Hook Modes (for in-phase/phase only):
#   - oci-hook:   Uses OCI startContainer hook (runs BEFORE container starts)
#   - ld-preload: Uses LD_PRELOAD mechanism (runs AFTER container starts) (default)
#
# Architecture Support:
#   - x86: Local x86 machine (default)
#   - agx-orin: NVIDIA AGX Orin via SSH
#
# Supports two scenarios:
#   1. Quick Deployment: Deploy all tasks at once, run, delete tasks only
#   2. K3s Cluster Restart: Full cluster restart between each run
#
# Usage: sudo ./experiments/run_k8s_experiments.sh --scenario 1 --nums 10
#        sudo ./experiments/run_k8s_experiments.sh --scenario 1 --nums 10 --mode vanilla
#        sudo ./experiments/run_k8s_experiments.sh --scenario 1 --nums 10 --mode in-phase
#        sudo ./experiments/run_k8s_experiments.sh --scenario 1,2 --nums 10 --arch x86 --mode phase
#        sudo ./experiments/run_k8s_experiments.sh --scenario 1 --nums 10 --mode phase --hook-mode oci-hook
#
# Arguments:
#   --scenario SCENARIOS    Comma-separated scenario numbers (1, 2, or 1,2) [required]
#   --nums NUM_RUNS         Number of experiment runs per scenario (default: 10)
#   --arch ARCH             Target architecture: x86 or agx-orin (default: x86)
#   --mode MODE             Experiment mode: vanilla, in-phase, or phase (default: phase)
#   --hook-mode HOOK_MODE   Hook mode: oci-hook or ld-preload (default: ld-preload, only for in-phase/phase)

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
ARCH="x86"  # x86 or agx-orin
MODE="phase"  # vanilla, in-phase, or phase (default)
HOOK_MODE="ld-preload"  # oci-hook or ld-preload (default)

# AGX Orin SSH Configuration
ORIN_SSH_HOST="rtos-orin1@147.46.89.166"
ORIN_SSH_PORT="50023"
ORIN_WORKSPACE="/home/rtos-orin1/workspace/RTACC"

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
Usage: sudo $0 --scenario <scenarios> --nums <num_runs> [--arch <arch>] [--mode <mode>] [--hook-mode <hook_mode>]

Arguments:
  --scenario SCENARIOS    Comma-separated scenario numbers (1, 2, or 1,2) [required]
  --nums NUM_RUNS         Number of experiment runs per scenario (default: 10)
  --arch ARCH             Target architecture: x86 or agx-orin (default: x86)
  --mode MODE             Experiment mode: vanilla, in-phase, or phase (default: phase)
  --hook-mode HOOK_MODE   Hook mode: oci-hook or ld-preload (default: ld-preload, only for in-phase/phase)

Modes:
  vanilla:   NRI plugin disabled, phase daemon disabled
  in-phase:  NRI plugin enabled, phase daemon enabled with zero offsets (tests NRI hook)
  phase:     NRI plugin enabled, phase daemon enabled with calculated offsets (full system)

Hook Modes (only applicable when mode is in-phase or phase):
  oci-hook:   Uses OCI startContainer hook (runs BEFORE container starts)
  ld-preload: Uses LD_PRELOAD mechanism (runs AFTER container starts) (default)

Architecture Support:
  - x86:       Local x86 machine (uses local kubectx 'default')
  - agx-orin:  NVIDIA AGX Orin via SSH (uses kubectx 'agx-orin')

Environment Setup:
  - x86:       Runs local realtime setup script
  - agx-orin:  Runs realtime setup via SSH on remote AGX Orin

Examples:
  sudo $0 --scenario 1 --nums 10                           # Default: NRI enabled, calculated offsets, ld-preload
  sudo $0 --scenario 2 --nums 5 --mode vanilla             # NRI disabled
  sudo $0 --scenario 1,2 --nums 20 --arch agx-orin         # AGX Orin, default mode
  sudo $0 --scenario 1 --nums 10 --mode in-phase           # Test NRI hook with zero offsets, ld-preload
  sudo $0 --scenario 1 --nums 10 --mode phase              # Full phase system (same as default)
  sudo $0 --scenario 1 --nums 10 --mode phase --hook-mode oci-hook   # Full phase system with OCI hook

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
        --arch)
            ARCH="$2"
            if [[ "$ARCH" != "x86" && "$ARCH" != "agx-orin" ]]; then
                log_error "Invalid architecture: $ARCH (must be x86 or agx-orin)"
                exit 1
            fi
            shift 2
            ;;
        --mode)
            MODE="$2"
            if [[ "$MODE" != "vanilla" && "$MODE" != "in-phase" && "$MODE" != "phase" ]]; then
                log_error "Invalid mode: $MODE (must be vanilla, in-phase, or phase)"
                exit 1
            fi
            shift 2
            ;;
        --hook-mode)
            HOOK_MODE="$2"
            if [[ "$HOOK_MODE" != "oci-hook" && "$HOOK_MODE" != "ld-preload" ]]; then
                log_error "Invalid hook mode: $HOOK_MODE (must be oci-hook or ld-preload)"
                exit 1
            fi
            shift 2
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
# Architecture Setup Functions
# =========================================

setup_environment() {
    log_info "Setting up environment for architecture: $ARCH"

    case "$ARCH" in
        x86)
            log_info "Setting up x86 environment (local machine)..."

            # 1. Setup realtime environment
            log_info "Running realtime setup for x86..."
            if ! sudo "$BASE_DIR/scripts/setup/rtacc-realtime-setup.sh" --arch x86; then
                log_error "Failed to run realtime setup for x86"
                return 1
            fi
            log_success "x86 environment setup complete"
            ;;

        agx-orin)
            log_info "Setting up agx-orin environment (local machine)..."

            log_info "Running realtime setup for agx-orin..."
            if ! sudo "$BASE_DIR/scripts/setup/rtacc-realtime-setup.sh" --arch agx-orin; then
                log_error "Failed to run realtime setup for agx-orin"
                return 1
            fi


            log_success "AGX Orin environment setup complete"
            ;;
    esac

    return 0
}

update_configmap_arch() {
    log_info "Updating ConfigMap with ARCH: $ARCH"

    local temp_configmap=$(mktemp)

    # Get current configmap and update ARCH field
    kubectl get configmap global-env -n $NAMESPACE -o yaml | \
        sed "s/^  ARCH: .*/  ARCH: \"$ARCH\"/" > "$temp_configmap"

    if ! kubectl apply -f "$temp_configmap"; then
        log_error "Failed to update ConfigMap with ARCH: $ARCH"
        rm "$temp_configmap"
        return 1
    fi

    rm "$temp_configmap"
    log_success "ConfigMap updated with ARCH: $ARCH"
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

    # Delete services
    kubectl delete service -n $NAMESPACE --all --ignore-not-found=true 2>/dev/null || true

    # Delete configmap (our specific configmap)
    kubectl delete configmap global-env -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true

    log_success "Cleanup complete"
    exit 1
}

trap cleanup SIGINT SIGTERM

# =========================================
# Core K8s Operations
# =========================================

setup_infrastructure() {
    log_info "Setting up K8s infrastructure..."

    # 1. Setup environment based on architecture
    log_info "Step 1: Setting up environment for $ARCH..."
    if ! setup_environment; then
        log_error "Failed to setup environment"
        return 1
    fi

    sleep 2

    # 2. Call deploy-setup.sh for base infrastructure
    log_info "Step 2: Calling deploy-setup.sh for base infrastructure (mode: $MODE)..."

    # Build deploy-setup.sh command based on mode
    local deploy_setup_cmd="$K8S_DIR/deploy-setup.sh"

    case "$MODE" in
        vanilla)
            log_info "  Mode: vanilla (NRI plugin disabled, phase daemon disabled)"
            deploy_setup_cmd="$deploy_setup_cmd --disable-nri --disable-phase-daemon"
            ;;
        in-phase)
            log_info "  Mode: in-phase (NRI plugin enabled, phase daemon enabled with zero offsets)"
            deploy_setup_cmd="$deploy_setup_cmd --enable-nri --enable-phase-daemon"
            ;;
        phase)
            log_info "  Mode: phase (NRI plugin enabled, phase daemon enabled with calculated offsets)"
            deploy_setup_cmd="$deploy_setup_cmd --enable-nri --enable-phase-daemon"
            ;;
    esac

    if ! $deploy_setup_cmd; then
        log_error "Infrastructure setup failed"
        return 1
    fi

    # 3. Modify phase offsets if in-phase mode (set to 0)
    if [ "$MODE" = "in-phase" ]; then
        log_info "Step 3: Setting phase offsets to 0 for in-phase mode..."
        local temp_configmap=$(mktemp)
        kubectl get configmap phase-offsets -n $NAMESPACE -o yaml 2>/dev/null | \
            sed 's/^\([[:space:]]*[a-z-]*\.phase:[[:space:]]*\)"[0-9]*"/\1"0"/' > "$temp_configmap"
        kubectl apply -f "$temp_configmap" 2>/dev/null || true
        rm "$temp_configmap"
        log_success "Phase offsets set to 0"
    elif [ "$MODE" = "phase" ]; then
        log_info "Step 3: Using calculated phase offsets from ConfigMap"
    else
        log_info "Step 3: Skipping phase offset configuration (vanilla mode - no phase daemon)"
    fi

    # 3.5. Update hook mode if not vanilla
    if [ "$MODE" != "vanilla" ]; then
        log_info "Step 3.5: Setting hook mode to $HOOK_MODE..."
        local temp_hook_configmap=$(mktemp)
        kubectl get configmap nri-phase-hook-config -n $NAMESPACE -o yaml 2>/dev/null | \
            sed "s/^  PHASE_HOOK_MODE: .*/  PHASE_HOOK_MODE: \"$HOOK_MODE\"/" > "$temp_hook_configmap"
        kubectl apply -f "$temp_hook_configmap" 2>/dev/null || true
        rm "$temp_hook_configmap"
        log_success "Hook mode set to $HOOK_MODE"

        # Restart NRI plugin DaemonSet to apply the new hook mode
        log_info "Restarting NRI plugin DaemonSet..."
        kubectl rollout restart daemonset -n $NAMESPACE nri-phase-hook 2>/dev/null || true
        sleep 5
        log_success "NRI plugin DaemonSet restarted"
    else
        log_info "Step 3.5: Skipping hook mode configuration (vanilla mode - NRI disabled)"
    fi

    # 4. Update ConfigMap with correct ARCH value
    log_info "Step 4: Updating ConfigMap with ARCH value..."
    sleep 2
    if ! update_configmap_arch; then
        log_error "Failed to update ConfigMap with ARCH"
        return 1
    fi

    log_success "Infrastructure setup complete"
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

    # Setup infrastructure (will be preserved across cluster restarts)
    setup_infrastructure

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

    # Add suffix based on mode, hook mode (if applicable), and architecture
    if [ "$MODE" != "vanilla" ]; then
        experiment_name="${experiment_name}_${MODE}_${HOOK_MODE}_${ARCH}"
    else
        experiment_name="${experiment_name}_${MODE}_${ARCH}"
    fi

    EXPERIMENTS_DIR="$EXPERIMENTS_BASE_DIR/$experiment_name"

    log_info "========================================"
    log_info "K8s Experiment Runner"
    log_info "========================================"
    log_info "Mode: $MODE"
    log_info "Hook Mode: $HOOK_MODE"
    log_info "Architecture: $ARCH"
    log_info "Scenarios: $SCENARIOS"
    log_info "Runs per scenario: $NUM_RUNS"
    log_info "Execution time per run: ${EXEC_TIME}s"
    log_info ""
    log_info "Configuration:"
    case "$MODE" in
        vanilla)
            log_info "  - NRI Plugin: Disabled"
            log_info "  - Phase Daemon: Disabled"
            log_info "  - Hook Mode: N/A (vanilla mode)"
            ;;
        in-phase)
            log_info "  - NRI Plugin: Enabled"
            log_info "  - Phase Daemon: Enabled"
            log_info "  - Phase Offsets: 0 (in-phase test)"
            log_info "  - Hook Mode: $HOOK_MODE"
            ;;
        phase)
            log_info "  - NRI Plugin: Enabled"
            log_info "  - Phase Daemon: Enabled"
            log_info "  - Phase Offsets: Calculated (full phase system)"
            log_info "  - Hook Mode: $HOOK_MODE"
            ;;
    esac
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

    # Final cleanup (only experiment deployments, keep infrastructure)
    log_info "========================================"
    log_info "Final Cleanup (Experiment Resources Only)"
    log_info "========================================"

    # Delete only task deployments and logger
    delete_task_deployments
    kubectl delete deployment logger -n $NAMESPACE --ignore-not-found=true 2>/dev/null || true

    log_info "Note: Infrastructure resources (PV, PVC, Phase Daemon, namespace) are preserved"
    log_info "To clean up infrastructure, use: $K8S_DIR/undeploy.sh"

    log_success "Experiment resources cleaned up"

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
