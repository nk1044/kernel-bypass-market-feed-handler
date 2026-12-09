#!/usr/bin/env bash
#
# Phase 8 benchmark runner (Linux, needs sudo and scripts/net_up.sh).
#
# For each receive path and threading model, runs the simulator (namespace
# exch) into the feed handler RUNS times and saves everything under
# results/<host>/<timestamp>/. At the end it writes results.csv with one
# row per run, ready for scripts/plot_latency.py.
#
# Default workload: the market open (09:30:00 to 09:32:00), fast-forwarding
# everything before it so the books are correct, replayed at SPEED x.
#
# Usage: scripts/run_bench.sh [itch file] [paths...]
#   scripts/run_bench.sh data/12302019.NASDAQ_ITCH50 blocking recvmmsg busypoll kbusypoll xdp
#
# Environment overrides:
#   RUNS=5  SPEED=1  WINDOW_START=09:30:00  WINDOW_END=09:32:00
#   CORE=2  BOOK_CORE=3  SIM_CORE=1  RETRANS_CORE=0  THREADS="1 2"
#   XDP_IFACE=veth1  XDP_MODE=skb  BUILD=build-release
#   SIM_SPIN_US=1000000  simulator spins (never sleeps) when closer than this to a send;
#                    in a VM, sleeping vCPUs wake late, which makes the feed bursty
#   WARMUP=6696720   messages not measured: everything before the window
#                    (6,696,720 = first 09:30:00 message of 12302019.NASDAQ_ITCH50)

set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."

FILE="${1:-data/12302019.NASDAQ_ITCH50}"
shift || true
PATHS=("$@")
[[ ${#PATHS[@]} -eq 0 ]] && PATHS=(blocking recvmmsg busypoll kbusypoll xdp)

RUNS="${RUNS:-5}"
SPEED="${SPEED:-1}"
WINDOW_START="${WINDOW_START:-09:30:00}"
WINDOW_END="${WINDOW_END:-09:32:00}"
CORE="${CORE:-2}"
BOOK_CORE="${BOOK_CORE:-3}"
SIM_CORE="${SIM_CORE:-1}"
RETRANS_CORE="${RETRANS_CORE:-0}"
THREADS="${THREADS:-1 2}"
XDP_IFACE="${XDP_IFACE:-veth1}"
XDP_MODE="${XDP_MODE:-skb}"
BUILD="${BUILD:-build-release}"
WARMUP="${WARMUP:-6696720}"
SIM_SPIN_US="${SIM_SPIN_US:-1000000}"

SIM="$BUILD/simulator/exch_sim"
FH="$BUILD/feed_handler/feed_handler"
WIRE="$BUILD/feed_handler/wire_latency"

ip netns list | grep -q '^exch' || { echo "run scripts/net_up.sh first"; exit 1; }
[[ -x "$FH" ]] || { echo "build first: cmake --preset release && cmake --build --preset release"; exit 1; }

OUT="results/$(hostname)/$(date +%Y%m%d-%H%M%S)"
mkdir -p "$OUT"

# Machine details saved with every result set.
{
    echo "date:     $(date -Iseconds)"
    echo "commit:   $(git rev-parse --short HEAD)"
    echo "kernel:   $(uname -r)"
    echo "arch:     $(uname -m)"
    echo "cpu:      $(lscpu | grep -m1 'Model name' | cut -d: -f2 | xargs)"
    echo "cpus:     $(nproc)"
    echo "isolated: $(cat /sys/devices/system/cpu/isolated 2>/dev/null)"
    echo "clock:    $(cat /sys/devices/system/clocksource/clocksource0/current_clocksource)"
    echo "workload: $WINDOW_START-$WINDOW_END at ${SPEED}x, $RUNS runs, warm-up $WARMUP messages"
    echo "cores:    receive $CORE, book $BOOK_CORE, sim $SIM_CORE, retrans $RETRANS_CORE"
    echo "xdp:      $XDP_IFACE mode $XDP_MODE"
} > "$OUT/machine.txt"
cat "$OUT/machine.txt"

echo "path,threads,run,messages,throughput_mps,gaps,rx_p50,rx_p99,rx_p999,rx_max,wire_p50,wire_p99,wire_p999,wire_max" \
    > "$OUT/results.csv"

# Number after "label=" in a summary line, e.g. field "p99=" "$line"
field() {
    echo "$2" | grep -oE "$1[0-9]+" | head -1 | grep -oE '[0-9]+$'
}

for path in "${PATHS[@]}"; do
    for threads in $THREADS; do
        for run in $(seq 1 "$RUNS"); do
            tag="${path}_t${threads}_r${run}"
            dir="$OUT/$tag"
            mkdir -p "$dir"

            fh_args=(--path "$path" --threads "$threads" --core "$CORE" --book-core "$BOOK_CORE"
                     --sample-every 10 --csv "$dir/rx_latency.csv" --e2e-file "$dir/e2e.bin"
                     --warmup "$WARMUP" --idle-exit-s 10)
            prefix=()
            if [[ "$path" == "xdp" ]]; then
                fh_args+=(--iface "$XDP_IFACE" --xdp-mode "$XDP_MODE")
                prefix=(sudo)
            elif [[ "$path" == "kbusypoll" ]]; then
                prefix=(sudo)
            fi

            echo "==> $tag"
            "${prefix[@]}" "$FH" "${fh_args[@]}" > "$dir/feed_handler.txt" 2>&1 &
            fh_pid=$!
            sleep 1

            sudo ip netns exec exch "$SIM" --file "$FILE" --mode window \
                --window-start "$WINDOW_START" --window-end "$WINDOW_END" --speed "$SPEED" \
                --core "$SIM_CORE" --retrans-core "$RETRANS_CORE" --linger-s 3 \
                --spin-threshold-us "$SIM_SPIN_US" \
                --out "$dir/sim" > "$dir/sim.txt" 2>&1
            wait "$fh_pid"

            "$WIRE" "$dir/sim/send_times.bin" "$dir/e2e.bin" --csv "$dir/wire_latency.csv" \
                > "$dir/wire.txt" 2>&1

            rx=$(grep -m1 '^rx->book' "$dir/feed_handler.txt")
            wire=$(grep -m1 '^wire->book' "$dir/wire.txt")
            messages=$(grep -m1 'messages applied' "$dir/feed_handler.txt" | grep -oE '[0-9]+')
            mps=$(grep -m1 'throughput' "$dir/feed_handler.txt" | grep -oE '[0-9.]+' | head -1)
            gaps=$(grep -m1 '^gaps:' "$dir/feed_handler.txt" | grep -oE '[0-9]+' | head -1)

            echo "$path,$threads,$run,$messages,$mps,$gaps,$(field 'p50=' "$rx"),$(field 'p99=' "$rx"),$(field 'p99.9=' "$rx"),$(field 'max=' "$rx"),$(field 'p50=' "$wire"),$(field 'p99=' "$wire"),$(field 'p99.9=' "$wire"),$(field 'max=' "$wire")" \
                >> "$OUT/results.csv"
            echo "    $rx"
            echo "    $wire"
        done
    done
done

echo
echo "results: $OUT/results.csv"
echo "plot:    python3 scripts/plot_latency.py $OUT"
