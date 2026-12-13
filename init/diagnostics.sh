#!/bin/sh
# Diagnostic bundle used by the UI and the API.
echo "== mk7oss diagnostics =="
date -u
echo "== uname =="; uname -a
echo "== uptime =="; uptime
echo "== memory =="; free
echo "== mounts =="; mount
echo "== processes =="; ps w
echo "== wireless =="; iw dev 2>&1; iw list 2>&1 | head -80
echo "== interfaces =="; ifconfig -a 2>&1
echo "== routes =="; route -n 2>&1
echo "== uci =="; uci show 2>&1
echo "== firmware =="; cat /etc/pineapple/version 2>&1
echo "== kernel log =="; dmesg 2>&1 | tail -200
echo "== pineap log =="; tail -100 /var/log/pineap.log 2>&1
echo "== end =="
touch /tmp/mk7diag.done
