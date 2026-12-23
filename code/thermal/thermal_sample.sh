#!/usr/bin/env bash
# Read-only periodic sampler. Usage: ./thermal_sample.sh [seconds] [interval_seconds]
set -u

duration="${1:-30}"
interval="${2:-1}"

if ! [[ "$duration" =~ ^[0-9]+$ && "$interval" =~ ^[0-9]+$ ]] ||
   (( duration < 1 || interval < 1 )); then
    echo "usage: $0 [duration_seconds>=1] [interval_seconds>=1]" >&2
    exit 2
fi

printf '%s\n' 'timestamp uptime_s soc_temp_mC gpu_temp_mC cpu_khz governor cooling_cpufreq cooling_devfreq loadavg1'

end=$((SECONDS + duration))
while (( SECONDS < end )); do
    printf '%s %s %s %s %s %s %s %s %s\n' \
        "$(date -Is)" \
        "$(cut -d' ' -f1 /proc/uptime)" \
        "$(cat /sys/class/thermal/thermal_zone0/temp)" \
        "$(cat /sys/class/thermal/thermal_zone1/temp)" \
        "$(cat /sys/devices/system/cpu/cpufreq/policy0/scaling_cur_freq)" \
        "$(cat /sys/devices/system/cpu/cpufreq/policy0/scaling_governor)" \
        "$(cat /sys/class/thermal/cooling_device0/cur_state)" \
        "$(cat /sys/class/thermal/cooling_device1/cur_state)" \
        "$(cut -d' ' -f1 /proc/loadavg)"
    sleep "$interval"
done