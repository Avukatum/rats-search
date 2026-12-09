#!/usr/bin/env bash
# Linux /proc snapshots; arguments are output, samples, interval seconds.
set -eu
out=$1
samples=$2
interval=$3
[[ "$samples" =~ ^[1-9][0-9]*$ && "$interval" =~ ^[1-9][0-9]*$ ]] || exit 2
[[ ! -e "$out" ]] || { echo "Output already exists" >&2; exit 2; }
(set -o noclobber; printf 'timestamp\tname\tpid\tstartTicks\tcpuTicks\tclockHz\trssKiB\tthreads\tfdCount\n' > "$out")
hz=$(getconf CLK_TCK)
for ((i=0; i<samples; i++)); do
    timestamp=$(date --iso-8601=seconds)
    for dir in /proc/[0-9]*; do
        name=$(cat "$dir/comm" 2>/dev/null) || continue
        case "$name" in RatsSearch|KRSearch|searchd|krsearchd) ;; *) continue ;; esac
        stat=$(cat "$dir/stat" 2>/dev/null) || continue
        read -r -a fields <<< "$(printf '%s' "$stat" | sed 's/^.*) //')"
        [[ ${#fields[@]} -ge 20 ]] || continue
        cpu=$((fields[11]+fields[12]))
        rss=$(awk '/^VmRSS:/ {print $2}' "$dir/status" 2>/dev/null) || continue
        threads=$(awk '/^Threads:/ {print $2}' "$dir/status" 2>/dev/null) || continue
        fd=unknown
        if entries=$(ls -1 "$dir/fd" 2>/dev/null); then
            if [[ -z "$entries" ]]; then fd=0; else fd=$(printf '%s\n' "$entries" | wc -l); fi
        fi
        printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$timestamp" "$name" "${dir##*/}" "${fields[19]}" "$cpu" "$hz" "${rss:-unknown}" "${threads:-unknown}" "$fd" >> "$out"
    done
    if ((i+1<samples)); then sleep "$interval"; fi
done
