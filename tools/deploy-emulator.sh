#!/bin/bash
# Deploy the MK7OSS userspace into a running MK7Emu guest over SSH.
#
#   tools/deploy-emulator.sh [user@host] [--restore]
#
# Default host: root@172.16.42.1
# Default password: hak5pineapple (used through SSH_ASKPASS if provided)
#
# Environment:
#   SSH_OPTS        extra ssh/scp options
#   SSHPASS         password for the askpass helper
#   MK7_SSHPASS     path to an askpass script (default: generated temp script)
#
# The script:
#   1. builds the mipsel binary and packs binary + UI + init scripts;
#   2. copies them to /tmp and installs under /usr/sbin, /usr/share and
#      /etc/init.d, keeping the stock `/pineapple` app untouched;
#   3. disables S99pineapple/S99pineapd and enables mk7d/pineapd;
#   4. restarts both services and checks :1471.
#
# --restore re-enables the stock services and stops the replacement.
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
HOST=${1:-root@172.16.42.1}
MODE=${2:-deploy}

case "$HOST" in --*) MODE=$HOST; HOST=root@172.16.42.1 ;; esac

export SSH_ASKPASS=${MK7_SSHPASS:-}
if [ -z "$SSH_ASKPASS" ]; then
    SSH_ASKPASS=$(mktemp)
    printf '#!/bin/sh\necho "${SSHPASS:-hak5pineapple}"\n' > "$SSH_ASKPASS"
    chmod 700 "$SSH_ASKPASS"
    trap 'rm -f "$SSH_ASKPASS"' EXIT
fi
export SSH_ASKPASS_REQUIRE=force DISPLAY=${DISPLAY:-:0}
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null \
     -o PreferredAuthentications=password -o PubkeyAuthentication=no \
     -o ConnectTimeout=10 ${SSH_OPTS:-}"
SCP="scp -O -q -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null \
     -o PreferredAuthentications=password -o PubkeyAuthentication=no ${SSH_OPTS:-}"

if [ "$MODE" = "--restore" ]; then
    $SSH "$HOST" '
        /etc/init.d/mk7d stop 2>/dev/null || true
        /etc/init.d/pineapd stop 2>/dev/null || true
        killall -9 mk7d pineapd 2>/dev/null || true
        /etc/init.d/mk7d disable 2>/dev/null || true
        /etc/init.d/pineapd disable 2>/dev/null || true
        [ -x /etc/init.d/pineapple ] && /etc/init.d/pineapple enable
        [ -x /etc/init.d/pineapd ] && /etc/init.d/pineapd enable
        [ -x /etc/init.d/pineapple ] && /etc/init.d/pineapple start
        [ -x /etc/init.d/pineapd ] && /etc/init.d/pineapd start
        sleep 2; netstat -ltn | grep 1471 || true'
    exit 0
fi

cd "$HERE"
make device
TMP=$(mktemp /tmp/mk7oss-dist-XXXX.tgz)
tar czf "$TMP" -C "$HERE" build/mk7d.mips ui init firmware/mk7oss/files/etc/pineapple/diagnostics.sh
$SSH "$HOST" 'cat > /tmp/mk7oss-dist.tgz' < "$TMP"
rm -f "$TMP"
$SSH "$HOST" '
    set -e
    rm -rf /tmp/mk7oss-dist && mkdir -p /tmp/mk7oss-dist
    tar xzf /tmp/mk7oss-dist.tgz -C /tmp/mk7oss-dist
    mkdir -p /usr/share/mk7oss/ui /etc/pineapple/mk7oss /var/log
    cp /tmp/mk7oss-dist/build/mk7d.mips /usr/sbin/mk7d
    chmod 755 /usr/sbin/mk7d
    ln -sf /usr/sbin/mk7d /usr/sbin/pineapd
    ln -sf /usr/sbin/mk7d /usr/bin/mk7
    ln -sf /usr/sbin/mk7d /usr/bin/pineapple
    rm -rf /usr/share/mk7oss/ui
    mkdir -p /usr/share/mk7oss/ui
    cp -r /tmp/mk7oss-dist/ui/. /usr/share/mk7oss/ui/
    cp /tmp/mk7oss-dist/init/mk7d /tmp/mk7oss-dist/init/pineapd /etc/init.d/
    chmod 755 /etc/init.d/mk7d /etc/init.d/pineapd
    cp /tmp/mk7oss-dist/firmware/mk7oss/files/etc/pineapple/diagnostics.sh /etc/pineapple/diagnostics.sh
    chmod 755 /etc/pineapple/diagnostics.sh
    rm -f /etc/rc.d/S99pineapple /etc/rc.d/S99pineapd
    /etc/init.d/mk7d enable; /etc/init.d/pineapd enable
    /etc/init.d/mk7d restart; /etc/init.d/pineapd restart
    sleep 2
    netstat -ltn | grep 1471
    echo "mk7d: $(pidof mk7d)  pineapd: $(pidof pineapd)"
'
echo "deployed MK7OSS to $HOST"
