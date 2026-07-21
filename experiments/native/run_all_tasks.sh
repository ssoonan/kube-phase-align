#!/bin/bash

##############################################################################
# run_all_tasks.sh - Execute all tasks with TaskRunner
#
# This script launches all task configurations in parallel using main
# Each task runs in its own process with independent scheduler
#
# Usage:
#   ./experiments/native/run_all_tasks.sh [options]
#
# Options:
#   --debug         Enable debug logging (BUILD_TYPE_DEBUG)
#   --no-logger     Disable async UDP logging (use file logging)
#   --duration N    Run for N seconds then stop (default: run until Ctrl+C)
#   --arch ARCH     Set architecture (default: x86)
#   --phase-file F  Per-task phase offset config file path
#   --pinning       Pin tasks to CPU cores (0,1,2,...) using cgroup v2
#
# Environment Variables:
#   ARCH                    Architecture name (aadp|x86|agx-orin|rpi4)
#   LOG_BASE_PATH           Log directory (default: logs/)
#   LOGGER_IP               Logger server IP (default: 127.0.0.1)
#   ENABLE_ASYNC_LOGGING    Enable UDP logging (0|1, default: 1)
#   HYPER_PERIOD_MS         Hyper period (default: 6600)
#
##############################################################################

set -e  # Exit on error

# Default settings
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
BUILD_DIR="$PROJECT_ROOT/build"
CONFIG_DIR="$PROJECT_ROOT/benchmark/config/tasks"
LOG_DIR="$PROJECT_ROOT/logs"
DEFAULT_PHASE_FILE="$PROJECT_ROOT/benchmark/config/task_phases.conf"
# LD_PRELOAD="$PROJECT_ROOT/phase-system/hooks/libphase_hook.so"

# Configuration
ARCH="${ARCH:-x86}"
LOG_BASE_PATH="${LOG_BASE_PATH:-$LOG_DIR/}"
LOGGER_IP="${LOGGER_IP:-127.0.0.1}"
LOGGER_PORT="${LOGGER_PORT:-9999}"
ENABLE_ASYNC_LOGGING="${ENABLE_ASYNC_LOGGING:-1}"
HYPER_PERIOD_MS="${HYPER_PERIOD_MS:-6600}"

# Runtime options
DEBUG_MODE=0
DURATION=0
PINNING_MODE=0
PHASE_FILE="${PHASE_FILE:-$DEFAULT_PHASE_FILE}"

# Task list with their config files
declare -A TASK_CONFIGS=(
    ["lidar-grabber"]="lidar-grabber.yaml"
    ["canbus-polling"]="canbus-polling.yaml"
    ["dasm"]="dasm.yaml"
    ["localization"]="localization.yaml"
    ["ekf"]="ekf.yaml"
    ["sfm"]="sfm.yaml"
    ["lane"]="lane.yaml"
    ["detection"]="detection.yaml"
    ["planner"]="planner.yaml"
)

# Task phase offsets (ms): default immediate start (-1.0), overridden by phase file
declare -A TASK_PHASE_OFFSETS=()
for task_name in "${!TASK_CONFIGS[@]}"; do
    TASK_PHASE_OFFSETS["$task_name"]="-1.0"
done

load_phase_offsets() {
    local phase_file="$1"

    if [ ! -f "$phase_file" ]; then
        echo "[ERROR] Phase config file not found: $phase_file"
        echo "[ERROR] Use --phase-file <path> or create $DEFAULT_PHASE_FILE"
        exit 1
    fi

    while IFS= read -r line || [ -n "$line" ]; do
        # Remove comments and surrounding whitespace
        line="${line%%#*}"
        line="$(echo "$line" | sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//')"
        [ -z "$line" ] && continue

        if [[ "$line" != *=* ]]; then
            echo "[WARNING] Invalid phase line (ignored): $line"
            continue
        fi

        local task_name="${line%%=*}"
        local offset="${line#*=}"
        task_name="$(echo "$task_name" | sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//')"
        offset="$(echo "$offset" | sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//')"

        if [ -z "${TASK_CONFIGS[$task_name]+x}" ]; then
            echo "[WARNING] Unknown task in phase file (ignored): $task_name"
            continue
        fi

        if ! [[ "$offset" =~ ^-?[0-9]+([.][0-9]+)?$ ]]; then
            echo "[WARNING] Invalid offset for task '$task_name' (ignored): $offset"
            continue
        fi

        TASK_PHASE_OFFSETS["$task_name"]="$offset"
    done < "$phase_file"
}

# Parse command line arguments
while [[ $# -gt 0 ]]; do
    case $1 in
        --debug)
            DEBUG_MODE=1
            shift
            ;;
        --no-logger)
            ENABLE_ASYNC_LOGGING=0
            shift
            ;;
        --duration)
            DURATION="$2"
            shift 2
            ;;
        --arch)
            ARCH="$2"
            shift 2
            ;;
        --phase-file)
            PHASE_FILE="$2"
            shift 2
            ;;
        --pinning)
            PINNING_MODE=1
            shift
            ;;
        -h|--help)
            grep "^#" "$0" | grep -v "#!/bin/bash" | sed 's/^# //'
            exit 0
            ;;
        *)
            echo "Unknown option: $1"
            echo "Use --help for usage information"
            exit 1
            ;;
    esac
done

# Load per-task phase offsets from config file
load_phase_offsets "$PHASE_FILE"

# Banner
echo "=========================================="
echo "  TaskRunner - All Tasks Launcher"
echo "=========================================="
echo "Architecture: $ARCH"
echo "Log Path: $LOG_BASE_PATH"
echo "Async Logging: $ENABLE_ASYNC_LOGGING"
echo "Hyper Period: ${HYPER_PERIOD_MS}ms"
echo "Phase File: $PHASE_FILE"
if [ $PINNING_MODE -eq 1 ]; then
    echo "CPU Pinning: Enabled (cgroup v2)"
else
    echo "CPU Pinning: Disabled"
fi
if [ $DURATION -gt 0 ]; then
    echo "Duration: ${DURATION}s"
else
    echo "Duration: Infinite (Ctrl+C to stop)"
fi
echo "=========================================="
echo ""

# Check if running as root (required for SCHED_FIFO)
if [ "$EUID" -ne 0 ]; then
    echo "[WARNING] Not running as root - SCHED_FIFO may not work"
    echo "[WARNING] Run with: sudo $0 $@"
    echo ""
fi

# Create log directory
mkdir -p "$LOG_BASE_PATH"

# Check if main exists
if [ ! -x "$BUILD_DIR/main" ]; then
    echo "[ERROR] main not found: $BUILD_DIR/main"
    echo "[ERROR] Build it first: cmake --build build --target main"
    exit 1
fi

# Export environment variables
export ARCH
export LOG_BASE_PATH
export LOGGER_IP
export LOGGER_PORT
export ENABLE_ASYNC_LOGGING
export HYPER_PERIOD_MS
export SHARED_MEMORY_PATH="/dev/shm/rtacc"
# export LD_PRELOAD

# Array to store PIDs
declare -a TASK_PIDS=()
LOGGER_PID=""

# Cleanup function
cleanup() {
    echo ""
    echo "=========================================="
    echo "Stopping all tasks..."
    echo "=========================================="

    for pid in "${TASK_PIDS[@]}"; do
        if kill -0 "$pid" 2>/dev/null; then
            echo "Stopping task PID $pid..."
            kill -SIGTERM "$pid" 2>/dev/null || true
        fi
    done

    # Wait for all tasks to terminate
    sleep 1

    # Force kill if still running
    for pid in "${TASK_PIDS[@]}"; do
        if kill -0 "$pid" 2>/dev/null; then
            echo "Force killing PID $pid..."
            kill -SIGKILL "$pid" 2>/dev/null || true
        fi
    done

    # Stop logger server
    if [ -n "$LOGGER_PID" ] && kill -0 "$LOGGER_PID" 2>/dev/null; then
        echo "Stopping logger server (PID: $LOGGER_PID)..."
        kill -SIGTERM "$LOGGER_PID" 2>/dev/null || true
        sleep 0.5
        if kill -0 "$LOGGER_PID" 2>/dev/null; then
            kill -SIGKILL "$LOGGER_PID" 2>/dev/null || true
        fi
    fi

    echo "All tasks stopped"
    echo ""
    echo "Logs saved to: $LOG_BASE_PATH"

    # Cleanup cgroups
    cleanup_cgroups

    exit 0
}

# CPU pinning function using cgroup v2
pin_task_to_cpu() {
    local pid=$1
    local cpu_core=$2
    local task_name=$3

    # Check if cgroup v2 is mounted
    if [ ! -d "/sys/fs/cgroup" ]; then
        echo "[WARNING] cgroup v2 not mounted at /sys/fs/cgroup (skipping pinning)"
        return 0
    fi

    local cgroup_path="/sys/fs/cgroup/rtacc/${task_name}"

    # Create parent cgroup if not exists
    if [ ! -d "/sys/fs/cgroup/rtacc" ]; then
        if ! mkdir -p "/sys/fs/cgroup/rtacc" 2>/dev/null; then
            echo "[WARNING] Failed to create parent cgroup (may need root)"
            return 0
        fi

        # Enable cpuset controller in parent cgroup
        if [ -f "/sys/fs/cgroup/cgroup.subtree_control" ]; then
            echo "+cpuset" > "/sys/fs/cgroup/cgroup.subtree_control" 2>/dev/null || true
        fi
        if [ -f "/sys/fs/cgroup/rtacc/cgroup.subtree_control" ]; then
            echo "+cpuset" > "/sys/fs/cgroup/rtacc/cgroup.subtree_control" 2>/dev/null || true
        fi
    fi

    # Create task-specific cgroup
    if ! mkdir -p "$cgroup_path" 2>/dev/null; then
        echo "[WARNING] Failed to create cgroup for $task_name"
        return 0
    fi

    # Set cpuset.cpus (CPU core assignment)
    if [ -f "$cgroup_path/cpuset.cpus" ]; then
        if ! echo "$cpu_core" > "$cgroup_path/cpuset.cpus" 2>/dev/null; then
            echo "[WARNING] Failed to set cpuset.cpus for $task_name"
            rmdir "$cgroup_path" 2>/dev/null || true
            return 0
        fi
    else
        echo "[WARNING] cpuset.cpus not available in cgroup"
        rmdir "$cgroup_path" 2>/dev/null || true
        return 0
    fi

    # Set cpuset.mems (memory node assignment - use all available)
    if [ -f "$cgroup_path/cpuset.mems" ]; then
        # Copy parent's mems setting
        local parent_mems=$(cat /sys/fs/cgroup/rtacc/cpuset.mems.effective 2>/dev/null || echo "0")
        echo "$parent_mems" > "$cgroup_path/cpuset.mems" 2>/dev/null || echo "0" > "$cgroup_path/cpuset.mems" 2>/dev/null || true
    fi

    # Move process to cgroup
    if [ -f "$cgroup_path/cgroup.procs" ]; then
        if echo "$pid" > "$cgroup_path/cgroup.procs" 2>/dev/null; then
            echo "[PINNED] $task_name (PID: $pid) to CPU core $cpu_core via cgroup v2"
        else
            echo "[WARNING] Failed to move $task_name to cgroup (continuing anyway)"
            rmdir "$cgroup_path" 2>/dev/null || true
        fi
    else
        echo "[WARNING] cgroup.procs not available"
        rmdir "$cgroup_path" 2>/dev/null || true
    fi

    return 0
}

# Cleanup cgroups function
cleanup_cgroups() {
    if [ $PINNING_MODE -eq 1 ] && [ -d "/sys/fs/cgroup/rtacc" ]; then
        echo "Cleaning up cgroups..."

        # Remove task-specific cgroups
        for task_name in "${!TASK_CONFIGS[@]}"; do
            local cgroup_path="/sys/fs/cgroup/rtacc/${task_name}"
            if [ -d "$cgroup_path" ]; then
                # Kill any remaining processes in the cgroup
                if [ -f "$cgroup_path/cgroup.procs" ]; then
                    while read -r pid; do
                        [ -n "$pid" ] && kill -9 "$pid" 2>/dev/null || true
                    done < "$cgroup_path/cgroup.procs"
                fi
                rmdir "$cgroup_path" 2>/dev/null || true
            fi
        done

        # Remove parent cgroup
        rmdir "/sys/fs/cgroup/rtacc" 2>/dev/null || true
    fi
}

# Set up signal handlers
trap cleanup SIGINT SIGTERM

# Launch logger server if async logging is enabled
if [ $ENABLE_ASYNC_LOGGING -eq 1 ]; then
    echo "Starting logger server..."

    if [ ! -x "$BUILD_DIR/logger-server" ]; then
        echo "[ERROR] logger-server not found: $BUILD_DIR/logger-server"
        echo "[ERROR] Build it first: cmake --build build --target logger-server"
        exit 1
    fi

    if [ $DEBUG_MODE -eq 1 ]; then
        "$BUILD_DIR/logger-server" --log-path "$LOG_BASE_PATH" --port "$LOGGER_PORT" 2>&1 | tee "$LOG_BASE_PATH/logger-server.log" &
    else
        "$BUILD_DIR/logger-server" --log-path "$LOG_BASE_PATH" --port "$LOGGER_PORT" > "$LOG_BASE_PATH/logger-server.log" 2>&1 &
    fi

    LOGGER_PID=$!
    echo "[STARTED] Logger server (PID: $LOGGER_PID, port: $LOGGER_PORT)"
    echo ""

    # Wait for logger to initialize
    sleep 0.5
fi

# Launch all tasks
echo "Launching tasks..."
echo ""

# Counter for CPU pinning
CPU_CORE=1

for task_name in "${!TASK_CONFIGS[@]}"; do
    config_file="${TASK_CONFIGS[$task_name]}"
    offset="${TASK_PHASE_OFFSETS[$task_name]}"
    config_path="$CONFIG_DIR/$config_file"

    if [ ! -f "$config_path" ]; then
        echo "[WARNING] Config not found: $config_path (skipping $task_name)"
        continue
    fi

    # Set phase offset and task name
    export OFFSET_FOR_PHASE_MS="$offset"
    export TASK_NAME="$task_name"

    # Launch task in background
    log_file="$LOG_BASE_PATH/${task_name}.log"

    if [ $DEBUG_MODE -eq 1 ]; then
        # Debug mode: log to both file and stdout
        "$BUILD_DIR/main" "$config_path" 2>&1 | tee "$log_file" &
    else
        # Production mode: log to file only
        "$BUILD_DIR/main" "$config_path" > "$log_file" 2>&1 &
    fi

    TASK_PID=$!
    TASK_PIDS+=($TASK_PID)

    echo "[STARTED] $task_name (PID: $TASK_PID, offset: ${offset}ms)"

    # Pin to CPU core if pinning is enabled
    if [ $PINNING_MODE -eq 1 ]; then
        pin_task_to_cpu "$TASK_PID" "$CPU_CORE" "$task_name"
        : $((++CPU_CORE))
    fi

    # Small delay to avoid race conditions
    sleep 0.1
done

echo ""
echo "=========================================="
echo "All tasks launched (${#TASK_PIDS[@]} tasks)"
echo "=========================================="
echo ""
echo "Task PIDs: ${TASK_PIDS[*]}"
echo ""
echo "Press Ctrl+C to stop all tasks"
echo ""

# If duration is specified, wait and then stop
if [ $DURATION -gt 0 ]; then
    echo "Running for ${DURATION} seconds..."
    sleep "$DURATION"
    cleanup
else
    # Wait indefinitely
    wait
fi
