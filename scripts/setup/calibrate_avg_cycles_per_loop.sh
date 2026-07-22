#!/usr/bin/env bash
# Build and run the AArch64 avg_cycles_per_loop calibration helper.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
SOURCE="$SCRIPT_DIR/calibrate_avg_cycles_per_loop.c"
BINARY="${TMPDIR:-/tmp}/rtacc-calibrate-avg-cycles-per-loop"
HARDWARE_CONFIG="$PROJECT_ROOT/benchmark/config/hardware.yaml"
ARCH=""
CORE=""
EXTRA_ARGS=()

usage() {
    cat <<EOF
Usage: $0 --arch ARCH --core CPU [calibration options]

Required:
  --arch ARCH       hardware.yaml architecture key (for example: aadp)
  --core CPU        logical CPU to pin
Optional:
  --config PATH     hardware.yaml path
  --loops N         iterations per sample (default: 100000000)
  --samples N       number of samples (default: 14)
  --trim N          low/high samples discarded (default: 2)
  --cpu-freq-ghz F  override time-based fallback frequency
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --arch) ARCH="$2"; shift 2 ;;
        --core) CORE="$2"; shift 2 ;;
        --config) HARDWARE_CONFIG="$2"; shift 2 ;;
        --loops|--samples|--trim|--cpu-freq-ghz) EXTRA_ARGS+=("$1" "$2"); shift 2 ;;
        --help|-h) usage; exit 0 ;;
        *) echo "Unknown option: $1" >&2; usage >&2; exit 1 ;;
    esac
done

if [[ -z "$ARCH" || -z "$CORE" ]]; then
    echo "--arch and --core are required." >&2; usage >&2; exit 1
fi
if [[ ! -f "$HARDWARE_CONFIG" ]]; then
    echo "hardware config not found: $HARDWARE_CONFIG" >&2; exit 1
fi
FREQ_HZ=$(grep -A 4 "^  ${ARCH}:" "$HARDWARE_CONFIG" | awk '/cpu_frequency_hz:/ {print $2; exit}')
if [[ -z "$FREQ_HZ" || ! "$FREQ_HZ" =~ ^[0-9]+$ ]]; then
    echo "cpu_frequency_hz for '$ARCH' was not found in $HARDWARE_CONFIG" >&2; exit 1
fi
CPU_FREQ_GHZ=$(awk -v hz="$FREQ_HZ" 'BEGIN { printf "%.9f", hz / 1000000000 }')
"${CC:-cc}" -O2 -Wall -Wextra -std=c11 "$SOURCE" -o "$BINARY"
echo "[calibrate] built $BINARY"
echo "[calibrate] hardware profile=$ARCH fallback-frequency=${CPU_FREQ_GHZ}GHz"
CPU_FREQ_GHZ="$CPU_FREQ_GHZ" "$BINARY" --core "$CORE" "${EXTRA_ARGS[@]}"
