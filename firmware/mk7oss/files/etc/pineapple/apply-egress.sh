#!/bin/sh
# Put the client uplink interface into the WAN firewall zone with NAT when
# client egress is enabled (default on).  Called at boot and on UI changes.

wan=""
for s in $(uci show firewall 2>/dev/null | sed -n "s/^firewall\.\(@zone\[[0-9]*\]\)\.name='wan'\$/\1/p"); do
    wan="$s"
    break
done
[ -z "$wan" ] && exit 0

has_wcli=0
for n in $(uci -q get "firewall.$wan.network"); do
    [ "$n" = "wcli" ] && has_wcli=1
done

if [ -f /etc/pineapple/allow_egress ]; then
    [ "$has_wcli" = "1" ] || uci add_list "firewall.$wan.network=wcli"
    uci set "firewall.$wan.masq=1"
    uci set "firewall.$wan.mtu_fix=1"
else
    [ "$has_wcli" = "1" ] && uci del_list "firewall.$wan.network=wcli" 2>/dev/null
fi

fwd=0
for s in $(uci show firewall 2>/dev/null | sed -n "s/^firewall\.\(@forwarding\[[0-9]*\]\)=forwarding\$/\1/p"); do
    [ "$(uci -q get "firewall.$s.src")" = "lan" ] && [ "$(uci -q get "firewall.$s.dest")" = "wan" ] && fwd=1
done
if [ "$fwd" = "0" ]; then
    sec=$(uci add firewall forwarding)
    uci set "firewall.$sec.src=lan"
    uci set "firewall.$sec.dest=wan"
fi

uci commit firewall
exit 0
