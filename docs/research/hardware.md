# WiFi Pineapple Mark VII — hardware notes

These notes were assembled from the official firmware (2.1.3), the running
device under the MK7Emu emulator, OpenWrt's mt76x8 target data and Hak5's
public documentation. Where a value comes from the emulator rather than
physical hardware it is marked **(emu)**.

## Summary

| Component | Part | Notes |
| --- | --- | --- |
| SoC | MediaTek **MT7628AN** | MIPS 24KEc, 1 core, 575–580 MHz, ver 1 eco 2 |
| RAM | 256 MiB DDR2 | `mem=256M` in the stock `bootargs` |
| Boot flash | 32 MiB SPI NOR (W25Q256 class) | U-Boot + factory EEPROM + kernel + squashfs |
| Data storage | 2 GiB eMMC | MediaTek MSDC controller, OpenWrt overlay upper |
| 2.4 GHz radio | MT7628 integrated WMAC (`mt7603e`) | 2×2, 802.11n |
| USB radios | MT7601U (2.4 GHz) and MT76x2U-class (5 GHz) | stock kernel builds `mt7601u`, `mt76x02_usb` |
| Ethernet | USB-C Ethernet (ASIX/RTL8152 family drivers built in) | management link, 172.16.42.1/24 |
| USB | EHCI + OHCI host controller | radios and Ethernet are on the USB bus |
| LEDs | RGB status LED | on real hardware driven by an LED MCU; in the emulator by GPIO 0/2/3 |
| Button | reset button | GPIO 11 **(emu)**, runs `/etc/pineapple/button_script` |
| Console | UART0 @ 57600 8N1 | `console=ttyS0,57600`; UART2 is the U-Boot console |
| Power | USB-C, 5 V | no battery, no power switch |

## MTD layout

The stock kernel exposes this SPI NOR layout (identical on hardware and in the
emulator, from `/proc/mtd`):

```
mtd0  0x000000 192 KiB  u-boot
mtd1  0x030000  64 KiB  u-boot-env
mtd2  0x040000  64 KiB  factory      (MT76 EEPROM + MAC)
mtd3  0x050000 31.7 MiB firmware     (uImage + squashfs)
mtd4          kernel   (split from firmware by the uImage size)
mtd5          rootfs   (squashfs, read-only)
mtd6  8 MiB   rootfs_data (jffs2, unused when the eMMC overlay is present)
```

The factory partition carries the MT76 EEPROM magic and the base MAC that the
radios derive their addresses from.

## Processing and memory

`/proc/cpuinfo` on the device reports:

```
system type : MediaTek MT7628AN ver:1 eco:2
machine     : Hak5 WiFi Pineapple Mark 7
cpu model   : MIPS 24KEc V0.0
BogoMIPS    : 623.61
isa         : mips1 mips2 mips32r1 mips32r2
ASEs        : mips16 dsp
```

The 24KEc has **no FPU**. Everything userland, including the stock Go server
and this reimplementation, must be soft-float (`mipsel_24kc` musl-sf). This is
the single most common source of “Illegal instruction” when cross-compiling
for the device.

## Storage

The 2 GiB eMMC is attached to the MediaTek MSDC controller (`mtk-mmc`,
`ralink,mt7620-sdhci` compatible), not an SDHCI block. OpenWrt mounts it at
`/overlay` and uses it as the writable overlay, which is why the SPI flash can
stay read-only and byte-identical to the official image while packages,
configuration and (in this project) the replacement userspace persist.

`/overlay` is ext4 and shows ≈1.8 GiB free after a factory boot.

## Radios

Stock firmware builds these wireless drivers:

* `mt7603e` — the MT7628 integrated 2.4 GHz MAC/BBP.
* `mt7601u` — USB 2.4 GHz.
* `mt76x02_usb` / `mt76x2u` — USB 5 GHz (MT7610/MT7612 family).

The Mark VII is therefore tri-radio in practice: an internal 2.4 GHz AP radio
and two USB radios. Stock userspace maps them to:

| Interface | Role |
| --- | --- |
| `wlan0` | Open AP |
| `wlan0-1` | Management AP (WPA2) |
| `wlan0-2` | Evil Enterprise AP |
| `wlan0-3` | Evil WPA AP |
| `wlan1`, `wlan1mon` | Recon monitor |
| `wlan2` | Wireless client (STA) |
| `wlan3mon` | optional external USB monitor |

In MK7Emu the physical MACs are replaced by `mac80211_hwsim` radios, so the
same interface names and roles exist but there is no real RF.

## LEDs and button

On physical hardware an MCU drives the RGB LED. `LEDMK7` talks to it over
`/dev/ttyS0` with textual HSV commands (`led0 H,S,V`, `pulse-speed S,L`,
`pulse-a`, `pulse-b`, `reset`). OpenWrt additionally exposes
`/sys/class/leds/{red,green,blue}:system` with the usual triggers
(`default-on`, `off`, `heartbeat`, `timer`, `netdev`, PHY activity), which is
what the web API edits. MK7OSS uses the sysfs/UCI path and keeps the
`LEDMK7`-compatible command surface available for scripts.

The reset button is active-low on GPIO 11 in the emulator. A short press runs
the user-editable `/etc/pineapple/button_script` (default: sync + reboot); a
long hold triggers a factory reset in stock firmware.

## Emulator deltas

MK7Emu models the SoC, boot ROM, U-Boot, SPI NOR, MSDC/eMMC, GPIO, LEDs,
button, UARTs, USB host controllers and the MT7628 Ethernet frame engine. It
does **not** model the MT7603/MT7601/MT76x2 MACs; instead the firmware is given
the official OpenWrt `mac80211_hwsim` module and three virtual radios. The
emulated board therefore differs from hardware in exactly two user-visible
ways: no real RF and no USB radio enumeration (`lsusb` shows only root hubs).
Everything above the driver layer is the official firmware.
