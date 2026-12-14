#!/bin/sh
# MK7OSS diagnostics collector.
# Output is redirected by mk7d to /tmp/mk7diag.txt.

echo "== WiFi Pineapple MK7 diagnostics =="
date
echo
echo "== firmware =="
cat /etc/openwrt_release 2>/dev/null
cat /etc/pineapple/version 2>/dev/null | head -3
uname -a
echo
echo "== uptime / load =="
uptime
cat /proc/loadavg 2>/dev/null
echo
echo "== memory / storage =="
free
df -h
echo
echo "== cpu =="
cat /proc/cpuinfo 2>/dev/null
echo
echo "== network =="
ip addr 2>/dev/null
ip route 2>/dev/null
echo
echo "== wireless =="
iw dev 2>/dev/null
iwinfo 2>/dev/null
echo
echo "== uci =="
uci show 2>/dev/null
echo
echo "== mounts =="
mount
echo
echo "== processes =="
ps w 2>/dev/null
echo
echo "== system log (last 200) =="
logread 2>/dev/null | tail -n 200
echo
echo "== kernel log (last 200) =="
dmesg 2>/dev/null | tail -n 200
echo
echo "== end of diagnostics =="
