#!/usr/bin/env bash
#
# Force-removes any XDP program from an interface (Linux, needs sudo).
#
# feed_handler detaches its program on a normal exit or Ctrl+C. If it
# crashed or was killed with -9, the program stays attached and keeps
# redirecting the feed to a socket that no longer exists. Run this then.
#
# Usage: scripts/xdp_detach.sh [interface]     (default veth1)

set -uo pipefail

IFACE="${1:-veth1}"

if [[ $EUID -ne 0 ]]; then
    exec sudo "$0" "$@"
fi

echo "==> before"
xdp-loader status "$IFACE" 2>/dev/null || ip link show "$IFACE"

xdp-loader unload "$IFACE" --all 2>/dev/null || true
ip link set dev "$IFACE" xdpgeneric off 2>/dev/null || true
ip link set dev "$IFACE" xdp off 2>/dev/null || true

echo "==> after"
xdp-loader status "$IFACE" 2>/dev/null || ip link show "$IFACE"
