#!/bin/sh
# First-boot migration for mk7oss.
# SPDX-License-Identifier: GPL-2.0-or-later

mkdir -p /etc/pineapple/mk7oss /var/log /root/handshakes /usr/share/mk7oss/ui
chmod 700 /etc/pineapple/mk7oss

# Stop the stock Hak5 userspace from racing us for port 1471 and the socket.
rm -f /etc/rc.d/S99pineapple /etc/rc.d/S99pineapd
[ -x /etc/init.d/mk7d ] && /etc/init.d/mk7d enable
[ -x /etc/init.d/pineapd ] && /etc/init.d/pineapd enable

# Preserve the stock SSID pool on first start.
if [ -f /etc/pineapple/pineapple.db ] && [ ! -f /etc/pineapple/mk7oss/.imported ]; then
	touch /etc/pineapple/mk7oss/.imported
fi

# Sensible defaults for a fresh overlay.
uci -q get pineap.@config[0] >/dev/null 2>&1 || {
	uci batch <<-EOC
		set pineap.config=config
		set pineap.@config[0].autostart='on'
		set pineap.@config[0].pineap_interface='wlan1mon'
		set pineap.@config[0].handshakes_path='/root/handshakes/'
		set pineap.@config[0].recon_db_path='/root/recon.db'
		set pineap.@config[0].evil_ap_handshakes='on'
		commit pineap
	EOC
}

# Restart the control plane so it picks up the new binary.
[ -x /etc/init.d/mk7d ] && /etc/init.d/mk7d restart

exit 0
