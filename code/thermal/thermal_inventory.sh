#!/usr/bin/env bash
# Read-only inventory of CPU frequency, thermal zones and cooling devices.
# It does not change governors, trip points, frequency, power or service state.

set -u

section()
{
    printf '\n===== %s =====\n' "$*"
}

show_file()
{
    printf '%s: ' "${1##*/}"
    cat "$1" 2>&1 || printf '(unreadable or missing)\n'
}

section "system"
printf 'date: '; date -Is
printf 'kernel: '; uname -r
printf 'online cpus: '; cat /sys/devices/system/cpu/online 2>&1
printf 'loadavg: '; cat /proc/loadavg 2>&1
printf 'envmon: '; systemctl is-active envmon 2>&1 || true

section "cpufreq policies"
for p in /sys/devices/system/cpu/cpufreq/policy*; do
    [ -d "$p" ] || continue
    printf '\n--- %s\n' "$p"
    for f in scaling_driver scaling_governor \
             scaling_available_governors scaling_available_frequencies \
             scaling_min_freq scaling_max_freq scaling_cur_freq; do
        show_file "$p/$f"
    done
done

section "thermal zones"
for z in /sys/class/thermal/thermal_zone*; do
    [ -d "$z" ] || continue
    printf '\n--- %s\n' "$z"
    show_file "$z/type"
    show_file "$z/temp"

    for tf in "$z"/trip_point_*_type; do
        [ -e "$tf" ] || continue
        index="${tf##*/trip_point_}"
        index="${index%_type}"
        printf 'trip_point_%s_type: ' "$index"
        cat "$tf" 2>&1 || true
        printf 'trip_point_%s_temp: ' "$index"
        cat "$z/trip_point_${index}_temp" 2>&1 || true
    done
done

section "cooling devices"
for c in /sys/class/thermal/cooling_device*; do
    [ -d "$c" ] || continue
    printf '\n--- %s\n' "$c"
    for f in type max_state cur_state; do
        show_file "$c/$f"
    done
done