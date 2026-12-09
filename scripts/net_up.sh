#!/usr/bin/env bash
#
# Creates the test network (Linux, needs sudo):
#
#   namespace "exch"                       default namespace
#   veth0 10.10.0.1/24  <--- veth pair --->  veth1 10.10.0.2/24
#   (exchange simulator)                    (feed handler)
#
# The simulator's end lives in its own namespace so every packet really
# crosses the veth link (in one namespace the kernel would short-cut local
# traffic), which is also what AF_XDP needs.
#
# Safe to re-run: it deletes anything left from a previous run first.

set -euo pipefail

NS=exch
SIM_IF=veth0
RCV_IF=veth1
SIM_IP=10.10.0.1/24
RCV_IP=10.10.0.2/24

if [[ $EUID -ne 0 ]]; then
    exec sudo "$0" "$@"
fi

echo "==> cleaning up old setup"
ip link del "$RCV_IF" 2>/dev/null || true
ip netns del "$NS" 2>/dev/null || true

echo "==> creating namespace $NS and veth pair"
ip netns add "$NS"
ip link add "$SIM_IF" type veth peer name "$RCV_IF"

# Moving an interface into a namespace clears its addresses, so move first.
ip link set "$SIM_IF" netns "$NS"

echo "==> simulator side ($NS)"
ip netns exec "$NS" ip link set lo up
ip netns exec "$NS" ip addr add "$SIM_IP" dev "$SIM_IF"
ip netns exec "$NS" ip link set "$SIM_IF" up
ip netns exec "$NS" ip link set "$SIM_IF" multicast on
ip netns exec "$NS" ip route add 239.0.0.0/8 dev "$SIM_IF"

echo "==> receiver side (default namespace)"
ip addr add "$RCV_IP" dev "$RCV_IF"
ip link set "$RCV_IF" up
ip link set "$RCV_IF" multicast on

echo
echo "--- $NS ---"
ip netns exec "$NS" ip -br addr show "$SIM_IF"
echo "--- default ---"
ip -br addr show "$RCV_IF"

echo
echo "==> ping check"
ping -c1 -W1 10.10.0.1 > /dev/null && echo "10.10.0.2 -> 10.10.0.1 OK"
ip netns exec "$NS" ping -c1 -W1 10.10.0.2 > /dev/null && echo "10.10.0.1 -> 10.10.0.2 OK"
