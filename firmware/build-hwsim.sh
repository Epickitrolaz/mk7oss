#!/bin/sh
# Build the mac80211_hwsim module that matches the MK7OSS kernel, for emulator
# testing only. The module is written to firmware/out/mac80211_hwsim.ko and is
# NOT included in the firmware image.
#
# Run as root inside the OpenWrt build container after the main image build:
#   /work/mk7oss/firmware/build-hwsim.sh [/work/openwrt-mk7/src]
set -e

SRC=${1:-/work/openwrt-mk7/src}
HERE=$(cd "$(dirname "$0")" && pwd)
OUT="$HERE/out"
mkdir -p "$OUT"

su builder -c "cd '$SRC' && \
    sed -i 's/^# CONFIG_PACKAGE_kmod-mac80211-hwsim is not set/CONFIG_PACKAGE_kmod-mac80211-hwsim=y/' .config && \
    make defconfig >/dev/null && \
    make package/kernel/mac80211/compile -j4" >/tmp/hwsim-build.log 2>&1 || {
        tail -20 /tmp/hwsim-build.log >&2; exit 1; }

KO=$(find "$SRC/build_dir" -path '*ipkg-*' -name mac80211_hwsim.ko | head -1)
[ -n "$KO" ] || { echo "mac80211_hwsim.ko not found" >&2; exit 1; }
cp -f "$KO" "$OUT/mac80211_hwsim.ko"

su builder -c "cd '$SRC' && \
    sed -i 's/^CONFIG_PACKAGE_kmod-mac80211-hwsim=y/# CONFIG_PACKAGE_kmod-mac80211-hwsim is not set/' .config && \
    make defconfig >/dev/null"

echo "wrote $OUT/mac80211_hwsim.ko"
