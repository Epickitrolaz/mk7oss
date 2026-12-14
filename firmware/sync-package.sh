#!/bin/sh
# Stage the repository sources into the OpenWrt package and copy the package
# into an OpenWrt build tree.
#
# Run inside the build container as root (it stages files owned by root and
# hands the build-tree copy to the "builder" user):
#
#   /work/mk7oss/firmware/sync-package.sh [package-destination]
#
# Default destination: /work/openwrt-mk7/src/package/mk7oss
set -e

HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/.." && pwd)
PKG="$REPO/firmware/mk7oss"
DST=${1:-/work/openwrt-mk7/src/package/mk7oss}

rm -rf "$PKG/src"
mkdir -p "$PKG/src"
cp -a "$REPO/src/." "$PKG/src/"
mkdir -p "$PKG/src/vendor"
cp -a "$REPO/vendor/." "$PKG/src/vendor/"

rm -rf "$PKG/files/usr/share/mk7oss/ui"
mkdir -p "$PKG/files/usr/share/mk7oss/ui"
cp -a "$REPO/ui/." "$PKG/files/usr/share/mk7oss/ui/"

rm -rf "$DST"
mkdir -p "$DST"
cp -a "$PKG/." "$DST"/
if [ "$(id -u)" = 0 ]; then
    chown -R builder:builder "$DST" 2>/dev/null || true
fi
echo "staged $PKG -> $DST"
