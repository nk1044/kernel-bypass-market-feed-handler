#!/usr/bin/env bash
#
# Simulator integration tests over the veth pair (Linux, needs sudo and
# scripts/net_up.sh). Prints PASS or FAIL per case.
#
#   1. clean run, 1M messages: zero gaps, all messages, end of session
#   2. faults (drop / burst / reorder / duplicate) with a fixed seed:
#      mold_dump sees gaps; the fault log is reproducible
#   3. retransmission over the wire: requested range comes back complete
#   4. timed mode (scaled) over a short window: runs and reports lateness
#
# Usage: scripts/sim_integration.sh [itch file] [build dir]

set -uo pipefail

FILE="${1:-data/12302019.NASDAQ_ITCH50}"
BUILD="${2:-build-release}"
SIM="$BUILD/simulator/exch_sim"
DUMP="$BUILD/simulator/mold_dump"
OUT="$(mktemp -d /tmp/sim_integration.XXXX)"
LIMIT=1000000
PASS=0
FAIL=0

cd "$(dirname "${BASH_SOURCE[0]}")/.."

[[ -x "$SIM" && -x "$DUMP" ]] || { echo "build first: cmake --preset release && cmake --build --preset release"; exit 1; }
[[ -f "$FILE" ]] || { echo "missing $FILE (scripts/fetch_itch.sh)"; exit 1; }
ip netns list | grep -q '^exch' || { echo "run scripts/net_up.sh first"; exit 1; }

result() {
    if [[ "$2" == "ok" ]]; then
        echo "PASS  $1"; PASS=$((PASS + 1))
    else
        echo "FAIL  $1  ($2)"; FAIL=$((FAIL + 1))
    fi
}

# Runs mold_dump (default namespace) and exch_sim (namespace exch) together.
# $1 = case name, rest = extra exch_sim options
run_pair() {
    local name="$1"; shift
    "$DUMP" --idle-exit-s 5 --gaps-file "$OUT/$name.gaps.csv" > "$OUT/$name.dump.txt" 2>&1 &
    local dump_pid=$!
    sleep 0.5
    sudo ip netns exec exch "$SIM" --file "$FILE" --limit-messages "$LIMIT" --linger-s 1 \
        --out "$OUT/$name" "$@" > "$OUT/$name.sim.txt" 2>&1
    wait "$dump_pid"
}

value() {  # value <file> <label>  -> first number after the label
    grep -m1 "$2" "$1" | grep -oE '[0-9]+' | head -1
}

echo "output: $OUT"

# 1. clean run
run_pair clean
gaps=$(value "$OUT/clean.dump.txt" '^gaps:')
msgs=$(value "$OUT/clean.dump.txt" '^messages:')
eos=$(grep -c 'end of session:   yes' "$OUT/clean.dump.txt")
if [[ "$gaps" == 0 && "$msgs" == "$LIMIT" && "$eos" == 1 ]]; then
    result "clean run ($LIMIT messages, 0 gaps)" ok
else
    result "clean run" "gaps=$gaps messages=$msgs eos=$eos"
fi

# 2. faults, each on its own, plus reproducibility
for fault in "--drop 0.001" "--burst-drop 0.0005,10" "--reorder 0.001,3" "--duplicate 0.001"; do
    name="fault_$(echo "$fault" | tr -dc 'a-z')"
    # shellcheck disable=SC2086
    run_pair "$name" $fault --seed 42
    gaps=$(value "$OUT/$name.dump.txt" '^gaps:')
    faults=$(($(wc -l < "$OUT/$name/faults.csv") - 1))
    if [[ "$faults" -gt 0 ]] && { [[ "$fault" == --duplicate* ]] || [[ "$gaps" -gt 0 ]]; }; then
        result "$fault ($faults faults, $gaps gaps)" ok
    else
        result "$fault" "faults=$faults gaps=$gaps"
    fi
done

# shellcheck disable=SC2086
run_pair repeat --drop 0.001 --seed 42
if cmp -s "$OUT/fault_drop/faults.csv" "$OUT/repeat/faults.csv"; then
    result "same seed gives identical faults.csv" ok
else
    result "same seed gives identical faults.csv" "files differ"
fi

# 3. retransmission over the wire
sudo ip netns exec exch "$SIM" --file "$FILE" --limit-messages "$LIMIT" --linger-s 3 \
    --out "$OUT/retrans" > "$OUT/retrans.sim.txt" 2>&1 &
sim_pid=$!
sleep 1
"$DUMP" --session "$(basename "$FILE" | cut -d. -f1)" --request 500000,1000 > "$OUT/retrans.dump.txt" 2>&1
got=$(value "$OUT/retrans.dump.txt" '^received')
wait "$sim_pid"
if [[ "$got" == 1000 ]]; then
    result "retransmission of 1000 messages" ok
else
    result "retransmission" "received=$got"
fi

# 4. timed mode: 1 minute of the market open, 60x faster
"$DUMP" --idle-exit-s 5 > "$OUT/timed.dump.txt" 2>&1 &
dump_pid=$!
sleep 0.5
sudo ip netns exec exch "$SIM" --file "$FILE" --mode window --window-start 09:30:00 \
    --window-end 09:31:00 --speed 60 --linger-s 1 --out "$OUT/timed" > "$OUT/timed.sim.txt" 2>&1
wait "$dump_pid"
gaps=$(value "$OUT/timed.dump.txt" '^gaps:')
if [[ "$gaps" == 0 ]]; then
    result "window mode 09:30-09:31 at 60x ($(grep 'late packets' "$OUT/timed.sim.txt" | xargs))" ok
else
    result "window mode" "gaps=$gaps"
fi

echo
echo "$PASS passed, $FAIL failed  (details in $OUT)"
[[ $FAIL -eq 0 ]]
