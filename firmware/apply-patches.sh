#!/bin/sh
# Apply the small source/build-tree changes required by the MK7OSS image.
#
# Run as root inside the OpenWrt build container:
#   /work/mk7oss/firmware/apply-patches.sh [/work/openwrt-mk7/src]
#
#  * fstools: keep using the eMMC overlay when the squashfs root UUID changes
#    (stock behaviour; upstream fstools refuses extroot on UUID mismatch).
#  * kernel: enable BRIDGE_NETFILTER so SKB_EXTENSIONS is built in, which the
#    OpenWrt mac80211_hwsim module needs for emulator testing.
set -e

SRC=${1:-/work/openwrt-mk7/src}
HERE=$(cd "$(dirname "$0")" && pwd)

mkdir -p "$SRC/package/system/fstools/patches"
cp -f "$HERE/patches/100-fstools-refresh-extroot-uuid.patch" \
      "$SRC/package/system/fstools/patches/"
chown builder:builder "$SRC/package/system/fstools/patches/100-fstools-refresh-extroot-uuid.patch" 2>/dev/null || true

KCFG="$SRC/target/linux/ramips/mt76x8/config-5.4"
if ! grep -q '^CONFIG_BRIDGE_NETFILTER=y' "$KCFG"; then
    echo 'CONFIG_BRIDGE_NETFILTER=y' >> "$KCFG"
fi

echo "patches applied to $SRC"
