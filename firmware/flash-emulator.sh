#!/bin/bash
# Install a built OpenWrt sysupgrade image into the MK7Emu SPI-NOR flash.
#
#   firmware/flash-emulator.sh <sysupgrade.bin>
#   firmware/flash-emulator.sh --restore
#
# Copies the firmware (uImage kernel + squashfs, same layout as the vendor
# image) into the "firmware" partition at 0x050000 of the existing 32 MiB
# flash, preserving U-Boot, its environment and the factory calibration area.
# The emulator must be stopped first.
set -euo pipefail

MK7EMU=${MK7EMU:-/var/roothome/.t3/projects/mk7emu}
RUNTIME=${RUNTIME:-$MK7EMU/runtime}
FW_OFF=$((0x050000))
FW_MAX=$((0x1fb0000))

if [ "${1:-}" = "--restore" ]; then
    [ -f "$RUNTIME/flash32.stock.bin" ] || { echo "no stock flash backup" >&2; exit 1; }
    cp -f "$RUNTIME/flash32.stock.bin" "$RUNTIME/flash32.bin"
    echo "restored stock firmware to $RUNTIME/flash32.bin"
    exit 0
fi

IMAGE=${1:?usage: flash-emulator.sh <sysupgrade.bin> | --restore}
[ -f "$IMAGE" ] || { echo "missing $IMAGE" >&2; exit 1; }
size=$(stat -c%s "$IMAGE")
[ "$size" -le "$FW_MAX" ] || { echo "firmware too large: $size > $FW_MAX" >&2; exit 1; }

[ -f "$RUNTIME/flash32.stock.bin" ] || cp -f "$RUNTIME/flash32.bin" "$RUNTIME/flash32.stock.bin"
cp -f "$RUNTIME/flash32.stock.bin" "$RUNTIME/flash32.bin"

dd if="$IMAGE" of="$RUNTIME/flash32.bin" bs=1 seek="$FW_OFF" conv=notrunc status=none
sync
echo "installed $(basename "$IMAGE") ($size bytes) at 0x$(printf %x "$FW_OFF") in $RUNTIME/flash32.bin"
