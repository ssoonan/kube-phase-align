#!/bin/bash
# =========================================
# Sequential K8s Experiment Runner
# =========================================
# Runs 5 experiments sequentially in background
# Safe for tmux-less environments (Yocto boards)
#
# Usage: nohup ./experiments/k8s/run_all_experiments.sh > experiments.log 2>&1 &
#        tail -f experiments.log

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
EXPERIMENT_SCRIPT="$SCRIPT_DIR/run_k8s_experiments.sh"

# Log configuration
TIMESTAMP=$(date +%Y%m%d_%H%M%S)
LOG_FILE="$SCRIPT_DIR/sequential_experiments_${TIMESTAMP}.log"

# Redirect all output to log file
exec > >(tee -a "$LOG_FILE") 2>&1

echo "==========================================="
echo "  Sequential K8s Experiments"
echo "==========================================="
echo "Start time: $(date)"
echo "Log file: $LOG_FILE"
echo ""

# Experiment configurations
declare -a EXPERIMENTS=(
    "vanilla --nums 20 --mode vanilla --arch aadp"
    "phase-ld-preload --nums 20 --mode phase --arch aadp --hook-mode ld-preload"
    "legacy-container-hook --nums 20 --mode phase --arch aadp --hook-mode oci-hook"
    "legacy-in-phase-container-hook --nums 20 --mode in-phase --arch aadp --hook-mode oci-hook"
    "in-phase-ld-preload --nums 20 --mode in-phase --arch aadp --hook-mode ld-preload"
)

TOTAL_EXPERIMENTS=${#EXPERIMENTS[@]}
CURRENT=0

for exp in "${EXPERIMENTS[@]}"; do
    CURRENT=$((CURRENT + 1))
    EXP_NAME=$(echo "$exp" | awk '{print $1}')
    EXP_ARGS=$(echo "$exp" | cut -d' ' -f2-)

    echo ""
    echo "==========================================="
    echo "  Experiment $CURRENT/$TOTAL_EXPERIMENTS: $EXP_NAME"
    echo "==========================================="
    echo "Command: $EXPERIMENT_SCRIPT --scenario 1 $EXP_ARGS"
    echo "Start time: $(date)"
    echo ""

    # Run experiment
    if $EXPERIMENT_SCRIPT --scenario 1 $EXP_ARGS; then
        echo ""
        echo "[✓] Experiment $EXP_NAME completed successfully"
        echo "End time: $(date)"
    else
        echo ""
        echo "[✗] Experiment $EXP_NAME failed with exit code $?"
        echo "End time: $(date)"
        echo ""
        echo "Continuing to next experiment..."
    fi

    # Cooldown period between experiments (optional)
    if [ $CURRENT -lt $TOTAL_EXPERIMENTS ]; then
        echo ""
        echo "Cooldown: 30 seconds before next experiment..."
        sleep 30
    fi
done

echo ""
echo "==========================================="
echo "  All Experiments Complete"
echo "==========================================="
echo "End time: $(date)"
echo "Results saved in: $LOG_FILE"
echo ""

# Summary
echo "Summary:"
echo "  Total experiments: $TOTAL_EXPERIMENTS"
echo "  Log file: $LOG_FILE"
echo ""
