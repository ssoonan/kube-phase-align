#!/bin/bash

##############################################################################
# run_all_tasks.sh - Execute all tasks with TaskRunner
#
# This script launches all task configurations in parallel using task-runner-main
# Each task runs in its own process with independent scheduler
#
# Usage:
#   ./scripts/run_all_tasks.sh [options]
#
# Options:
#   --debug         Enable debug logging (BUILD_TYPE_DEBUG)
#   --no-logger     Disable async UDP logging (use file logging)
#   --duration N    Run for N seconds then stop (default: run until Ctrl+C)
#   --arch ARCH     Set architecture (default: x86)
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
PROJECT_ROOT="$(dirname "$SCRIPT_DIR")"
BUILD_DIR="$PROJECT_ROOT/build"
CONFIG_DIR="$PROJECT_ROOT/config/tasks"
LOG_DIR="$PROJECT_ROOT/logs"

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

# Task list with their configs and phase offsets (ms)
declare -A TASK_CONFIGS=(
    ["lidar-grabber"]="lidar-grabber.yaml:0.0"
    ["canbus-polling"]="canbus-polling.yaml:0.0"
    ["dasm"]="dasm.yaml:0.0"
    ["localization"]="localization.yaml:0.0"
    ["ekf"]="ekf.yaml:0.0"
    ["sfm"]="sfm.yaml:0.0"
    ["lane"]="lane.yaml:0.0"
    ["detection"]="detection.yaml:0.0"
    ["planner"]="planner.yaml:0.0"
)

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

# Banner
echo "=========================================="
echo "  TaskRunner - All Tasks Launcher"
echo "=========================================="
echo "Architecture: $ARCH"
echo "Log Path: $LOG_BASE_PATH"
echo "Async Logging: $ENABLE_ASYNC_LOGGING"
echo "Hyper Period: ${HYPER_PERIOD_MS}ms"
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

# Check if task-runner-main exists
if [ ! -x "$BUILD_DIR/task-runner-main" ]; then
    echo "[ERROR] task-runner-main not found: $BUILD_DIR/task-runner-main"
    echo "[ERROR] Build it first: cmake --build build --target task-runner-main"
    exit 1
fi

# Export environment variables
export ARCH
export LOG_BASE_PATH
export LOGGER_IP
export LOGGER_PORT
export ENABLE_ASYNC_LOGGING
export HYPER_PERIOD_MS
export SHARED_MEMORY_BASE_PATH="/dev/shm/waters2019"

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

    exit 0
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

for task_name in "${!TASK_CONFIGS[@]}"; do
    IFS=':' read -r config_file offset <<< "${TASK_CONFIGS[$task_name]}"
    config_path="$CONFIG_DIR/$config_file"

    if [ ! -f "$config_path" ]; then
        echo "[WARNING] Config not found: $config_path (skipping $task_name)"
        continue
    fi

    # Set phase offset
    export OFFSET_FOR_PHASE_MS="$offset"

    # Launch task in background
    log_file="$LOG_BASE_PATH/${task_name}.log"

    if [ $DEBUG_MODE -eq 1 ]; then
        # Debug mode: log to both file and stdout
        "$BUILD_DIR/task-runner-main" "$config_path" 2>&1 | tee "$log_file" &
    else
        # Production mode: log to file only
        "$BUILD_DIR/task-runner-main" "$config_path" > "$log_file" 2>&1 &
    fi

    TASK_PID=$!
    TASK_PIDS+=($TASK_PID)

    echo "[STARTED] $task_name (PID: $TASK_PID, offset: ${offset}ms)"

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
