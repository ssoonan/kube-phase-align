#!/bin/bash
# RTACC Real-time Task Configuration Script
# Configures CPU frequency and RT scheduler permissions for real-time tasks

set -e

LOG_TAG="rtacc-realtime"

# Default architecture
ARCH="x86"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
HARDWARE_CONFIG="${PROJECT_ROOT}/benchmark/config/hardware.yaml"

log_info() {
    echo "[${LOG_TAG}] $1"
    logger -t "${LOG_TAG}" "$1"
}

log_error() {
    echo "[${LOG_TAG}] ERROR: $1" >&2
    logger -t "${LOG_TAG}" -p err "$1"
}

# Parse command line arguments
parse_arguments() {
    while [[ $# -gt 0 ]]; do
        case $1 in
            --arch)
                ARCH="$2"
                shift 2
                ;;
            --config)
                HARDWARE_CONFIG="$2"
                shift 2
                ;;
            --help)
                print_usage
                exit 0
                ;;
            *)
                log_error "Unknown option: $1"
                print_usage
                exit 1
                ;;
        esac
    done
}

print_usage() {
    echo "Usage: $0 [OPTIONS]"
    echo ""
    echo "Options:"
    echo "  --arch ARCH              Architecture (aadp, x86, agx-orin, rpi4). Default: x86"
    echo "  --config PATH            Path to hardware.yaml. Default: benchmark/config/hardware.yaml"
    echo "  --help                   Show this help message"
    echo ""
    echo "Examples:"
    echo "  $0 --arch aadp"
    echo "  $0 --arch agx-orin --config /path/to/hardware.yaml"
}

# Get CPU frequency from hardware.yaml based on architecture
get_cpu_frequency() {
    local arch="$1"

    if [[ ! -f "$HARDWARE_CONFIG" ]]; then
        log_error "Hardware config not found: $HARDWARE_CONFIG"
        return 1
    fi

    # Parse YAML to extract cpu_frequency_hz for the given architecture
    # Format: architectures -> arch -> cpu_frequency_hz
    local freq_hz=$(grep -A 4 "^  ${arch}:" "$HARDWARE_CONFIG" | grep "cpu_frequency_hz:" | awk '{print $2}')

    if [[ -z "$freq_hz" ]]; then
        log_error "Architecture '$arch' not found in $HARDWARE_CONFIG"
        return 1
    fi

    # Convert from Hz to kHz (divide by 1000)
    local freq_khz=$((freq_hz / 1000))

    echo "$freq_khz"
}

# Enable unlimited RT scheduling
configure_rt_scheduler() {
    log_info "Configuring RT scheduler (sched_rt_runtime_us = -1)"

    if echo -1 > /proc/sys/kernel/sched_rt_runtime_us 2>/dev/null; then
        log_info "RT scheduler configured successfully"
    else
        log_error "Failed to configure RT scheduler"
        return 1
    fi
}

# Set CPU frequency to fixed value
configure_cpu_frequency() {
    log_info "Configuring CPU frequency to ${CPU_FREQ_KHZ} kHz"

    local cpu_count=0
    local success_count=0

    # Set governor to userspace for manual frequency control
    for gov in /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor; do
        if [ -f "$gov" ]; then
            if echo "userspace" > "$gov" 2>/dev/null; then
                ((success_count++)) || true
            fi
            ((cpu_count++)) || true
        fi
    done

    if [ $cpu_count -eq 0 ]; then
        log_error "No CPU frequency scaling available"
        return 1
    fi

    log_info "Set governor to userspace on ${success_count}/${cpu_count} CPUs"

    # Set min frequency
    success_count=0
    for freq in /sys/devices/system/cpu/cpu*/cpufreq/scaling_min_freq; do
        if [ -f "$freq" ]; then
            if echo "${CPU_FREQ_KHZ}" > "$freq" 2>/dev/null; then
                ((success_count++)) || true
            fi
        fi
    done
    log_info "Set min frequency on ${success_count}/${cpu_count} CPUs"

    # Set max frequency
    success_count=0
    for freq in /sys/devices/system/cpu/cpu*/cpufreq/scaling_max_freq; do
        if [ -f "$freq" ]; then
            if echo "${CPU_FREQ_KHZ}" > "$freq" 2>/dev/null; then
                ((success_count++)) || true
            fi
        fi
    done
    log_info "Set max frequency on ${success_count}/${cpu_count} CPUs"

    # Force current frequency via scaling_setspeed
    success_count=0
    for setspeed in /sys/devices/system/cpu/cpu*/cpufreq/scaling_setspeed; do
        if [ -f "$setspeed" ]; then
            if echo "${CPU_FREQ_KHZ}" > "$setspeed" 2>/dev/null; then
                ((success_count++)) || true
            fi
        fi
    done
    log_info "Set scaling_setspeed on ${success_count}/${cpu_count} CPUs"

    # Verify frequency
    log_info "Current CPU frequencies:"
    for cur_freq in /sys/devices/system/cpu/cpu*/cpufreq/scaling_cur_freq; do
        if [ -f "$cur_freq" ]; then
            local cpu_name=$(echo "$cur_freq" | grep -oP 'cpu\d+')
            local freq_val=$(cat "$cur_freq")
            log_info "  ${cpu_name}: ${freq_val} kHz"
        fi
    done
}

# Main
main() {
    # Parse command line arguments
    parse_arguments "$@"

    # Retrieve CPU frequency from hardware.yaml
    CPU_FREQ_KHZ=$(get_cpu_frequency "$ARCH")
    if [[ $? -ne 0 ]]; then
        exit 1
    fi

    log_info "Starting RTACC real-time configuration"
    log_info "Architecture: $ARCH"
    log_info "CPU Frequency: $CPU_FREQ_KHZ kHz ($(echo "scale=2; $CPU_FREQ_KHZ / 1000000" | bc) GHz)"

    configure_rt_scheduler
    configure_cpu_frequency

    log_info "RTACC real-time configuration completed"
}

main "$@"
