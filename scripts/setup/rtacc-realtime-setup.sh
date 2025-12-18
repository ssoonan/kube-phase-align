#!/bin/bash
# RTACC Real-time Task Configuration Script
# Configures CPU frequency and RT scheduler permissions for real-time tasks

set -e

LOG_TAG="rtacc-realtime"
CPU_FREQ_KHZ=1710080  # 1.71 GHz
# CPU_FREQ_KHZ=2900000  # 1.71 GHz

log_info() {
    echo "[${LOG_TAG}] $1"
    logger -t "${LOG_TAG}" "$1"
}

log_error() {
    echo "[${LOG_TAG}] ERROR: $1" >&2
    logger -t "${LOG_TAG}" -p err "$1"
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
    log_info "Starting RTACC real-time configuration"

    configure_rt_scheduler
    configure_cpu_frequency

    log_info "RTACC real-time configuration completed"
}

main "$@"
