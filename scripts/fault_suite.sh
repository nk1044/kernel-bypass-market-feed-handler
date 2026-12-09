#!/usr/bin/env bash
#
# Phase 5 fault suite (Linux, needs sudo and scripts/net_up.sh).
#
# For every receive path and every fault mode, replays the first N messages
# through the simulator (in namespace exch) into the feed handler, and checks
# that the book snapshot at sequence SNAP is IDENTICAL to the file-based
# replay (itch_replay). Any lost, duplicated or reordered message would make
# the snapshots differ.
#
# Usage: scripts/fault_suite.sh [itch file] [paths...]
#   e.g. scripts/fault_suite.sh data/12302019.NASDAQ_ITCH50 blocking recvmmsg busypoll
#
# Environment overrides: N (messages, default 5000000), SNAP (default 4000000),
#   SPEED (scaled replay speed, default 2000), BUILD (default build-release),
#   ONLY (run just one fault mode, e.g. ONLY=lossy-retrans)

set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."

FILE="${1:-data/12302019.NASDAQ_ITCH50}"
shift || true
PATHS=("$@")
[[ ${#PATHS[@]} -eq 0 ]] && PATHS=(blocking recvmmsg busypoll)

N="${N:-5000000}"
SNAP="${SNAP:-4000000}"
SPEED="${SPEED:-2000}"
BUILD="${BUILD:-build-release}"
OUT="$(mktemp -d /tmp/fault_suite.XXXX)"

SIM="$BUILD/simulator/exch_sim"
FH="$BUILD/feed_handler/feed_handler"
REPLAY="$BUILD/feed_handler/itch_replay"

ip netns list | grep -q '^exch' || { echo "run scripts/net_up.sh first"; exit 1; }

FAULTS=(
    "none|"
    "drop|--drop 0.01"
    "burst|--burst-drop 0.001,20"
    "reorder|--reorder 0.01,3"
    "duplicate|--duplicate 0.01"
    "all|--drop 0.005 --burst-drop 0.0005,10 --reorder 0.005,3 --duplicate 0.005"
    "lossy-retrans|--drop 0.01 --retrans-faults on"
)

echo "output: $OUT"
echo "==> reference snapshot from the file (sequence $SNAP)"
"$REPLAY" "$FILE" --limit "$N" --snapshot-at "$SNAP" --snapshot-file "$OUT/reference.txt" > /dev/null

PASS=0
FAIL=0

for path in "${PATHS[@]}"; do
    for threads in 1 2; do
        for entry in "${FAULTS[@]}"; do
            name="${entry%%|*}"
            fault_args="${entry#*|}"
            [[ -n "${ONLY:-}" && "$name" != "$ONLY" ]] && continue
            tag="${path}_t${threads}_${name}"
            extra=()
            [[ "$path" == "xdp" ]] && extra=(--iface veth1)
            sudo_cmd=()
            [[ "$path" == "xdp" || "$path" == "kbusypoll" ]] && sudo_cmd=(sudo)

            "${sudo_cmd[@]}" "$FH" --path "$path" --threads "$threads" "${extra[@]}" \
                --snapshot-at "$SNAP" --snapshot-file "$OUT/$tag.txt" --idle-exit-s 5 \
                > "$OUT/$tag.fh.txt" 2>&1 &
            fh_pid=$!
            sleep 1

            # shellcheck disable=SC2086
            sudo ip netns exec exch "$SIM" --file "$FILE" --limit-messages "$N" \
                --mode scaled --speed "$SPEED" --batch-window-ns 1000000 \
                $fault_args --seed 11 --linger-s 3 --out "$OUT/$tag.sim" \
                > "$OUT/$tag.sim.txt" 2>&1
            wait "$fh_pid"

            stale=$(grep -m1 'book is:' "$OUT/$tag.fh.txt" | awk '{print $3}')
            if cmp -s "$OUT/reference.txt" "$OUT/$tag.txt"; then
                echo "PASS  $tag"
                PASS=$((PASS + 1))
            else
                echo "FAIL  $tag  (book: ${stale:-no output}; see $OUT/$tag.fh.txt)"
                FAIL=$((FAIL + 1))
            fi
        done
    done
done

echo
echo "$PASS passed, $FAIL failed"
[[ $FAIL -eq 0 ]]
