#!/bin/bash
# Provision a clean 2 GiB eMMC for testing a freshly built firmware image.
#
#   firmware/build-hwsim.sh              # once, in the build container
#   firmware/prepare-emulator-emmc.sh [output.img]
#
# The image contains:
#   * the vendor default root password (hak5pineapple),
#   * a mac80211_hwsim module built for this kernel (emulator radios),
#   * a wireless config matching the three virtual radios.
#
# No MK7OSS files are placed in the overlay, so the userspace under test comes
# exclusively from the SPI flash image. Run with the emulator stopped.
set -euo pipefail

MK7EMU=${MK7EMU:-/var/roothome/.t3/projects/mk7emu}
RUNTIME=${RUNTIME:-$MK7EMU/runtime}
OUT=${1:-$RUNTIME/emmc-mk7oss.img}
HERE=$(cd "$(dirname "$0")" && pwd)
KO=${MK7_HWSIM:-$HERE/out/mac80211_hwsim.ko}

MK7_RADIOS=0 "$MK7EMU/scripts/provision-emmc.sh" "$OUT" 2G hak5pineapple

if [ ! -f "$KO" ]; then
    echo "warning: $KO not found; the emulated device will have no radios" >&2
    echo "         run firmware/build-hwsim.sh in the build container first" >&2
else
    e2fsck -fy "$OUT" >/dev/null 2>&1 || true
    for d in /upper/lib /upper/lib/modules /upper/lib/modules/5.4.154 \
             /upper/etc/init.d /upper/etc/rc.d /upper/etc/config; do
        debugfs -w -R "mkdir $d" "$OUT" >/dev/null 2>&1 || true
    done
    debugfs -w -R "rm /upper/lib/modules/5.4.154/mac80211_hwsim.ko" "$OUT" >/dev/null 2>&1 || true
    debugfs -w -R "write $KO /upper/lib/modules/5.4.154/mac80211_hwsim.ko" "$OUT" >/dev/null

    cat > /tmp/mk7oss-hwsim.init <<'EOF'
#!/bin/sh /etc/rc.common
# Three virtual mac80211 radios (built with this firmware's kernel).
START=10

start() {
	insmod /lib/modules/5.4.154/mac80211_hwsim.ko radios=3 2>/dev/null || true
}
EOF
    debugfs -w -R "rm /upper/etc/init.d/hwsim" "$OUT" >/dev/null 2>&1 || true
    debugfs -w -R "write /tmp/mk7oss-hwsim.init /upper/etc/init.d/hwsim" "$OUT" >/dev/null
    debugfs -w -R 'sif /upper/etc/init.d/hwsim mode 0100755' "$OUT" >/dev/null
    debugfs -w -R 'rm /upper/etc/rc.d/S10hwsim' "$OUT" >/dev/null 2>&1 || true
    debugfs -w -R 'symlink /upper/etc/rc.d/S10hwsim ../init.d/hwsim' "$OUT" >/dev/null
    rm -f /tmp/mk7oss-hwsim.init
fi

debugfs -w -R "rm /upper/etc/config/wireless" "$OUT" >/dev/null 2>&1 || true
debugfs -w -R "write $HERE/emulator/wireless /upper/etc/config/wireless" "$OUT" >/dev/null

e2fsck -fy "$OUT" >/dev/null 2>&1 || true

[ -f "$RUNTIME/emmc.stock.img" ] || cp -f "$RUNTIME/emmc.img" "$RUNTIME/emmc.stock.img"
cp -f "$OUT" "$RUNTIME/emmc.img"
sync
echo "installed clean test eMMC at $RUNTIME/emmc.img"
