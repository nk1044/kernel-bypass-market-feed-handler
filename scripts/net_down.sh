#!/usr/bin/env bash
#
# Removes the test network created by net_up.sh (Linux, needs sudo).

set -uo pipefail

if [[ $EUID -ne 0 ]]; then
    exec sudo "$0" "$@"
fi

ip link del veth1 2>/dev/null && echo "removed veth pair" || echo "no veth pair"
ip netns del exch 2>/dev/null && echo "removed namespace exch" || echo "no namespace exch"
