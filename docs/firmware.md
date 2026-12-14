# MK7OSS firmware image

A normal OpenWrt 21.02.1 source build for the official
`hak5_wifi-pineapple-mk7` device profile (`ramips/mt76x8`) with the MK7OSS
userspace packaged on top. The stock Hak5 application, LuCI, Python and the
module/plugin framework are not present.

* Kernel: Linux 5.4.154 (OpenWrt 21.02.1)
* Image: `openwrt-ramips-mt76x8-hak5_wifi-pineapple-mk7-squashfs-sysupgrade.bin`
* Size: **6.3 MB** (stock Hak5 image: 24.9 MB)
* Overlay: whole eMMC `/dev/mmcblk0` mounted on `/overlay`, like the vendor
  firmware

## Layout

```
firmware/
  seed.config                 OpenWrt .config seed (target + packages)
  patches/                    fstools extroot patch
  sync-package.sh             stage repo sources and copy package into the tree
  apply-patches.sh            apply fstools patch + kernel config
  build-hwsim.sh              build emulator-only hwsim module
  flash-emulator.sh           write an image into the MK7Emu SPI flash
  prepare-emulator-emmc.sh    clean test eMMC with radios
  mk7oss/
    Makefile                  OpenWrt package
    files/etc/...             init scripts, UCI defaults, PineAP config
    files/usr/share/mk7oss/ui React bundle (staged by sync-package.sh)
    src/                      C sources + SQLite (staged by sync-package.sh)
```

`firmware/mk7oss/src` and `firmware/mk7oss/files/usr/share/mk7oss/ui` are
generated from the repository's `src/`, `vendor/` and `ui/` directories and
are not committed.

## Package set

On top of the device defaults (`kmod-usb2`, `kmod-usb-ohci`,
`kmod-mt7603`, `wpad-basic-wolfssl`):

* `mk7oss` — `/usr/sbin/mk7d`, `pineapd`/`pineapple`/`mk7` symlinks, init
  scripts, UCI defaults and the React UI.
* radios/USB — `kmod-mt7601u`, `kmod-mt76x2u`, `kmod-usb-net-asix`,
  `kmod-usb-net-asix-ax88179`, `kmod-usb-net-rtl8152`,
  `kmod-usb-net-cdc-ether`, `iw`, `iwinfo`.
* storage — `kmod-sdhci-mt7620`, `kmod-mmc`, `kmod-fs-ext4`,
  `kmod-fs-vfat`, `kmod-fs-msdos`, `block-mount`.
* `px5g-wolfssl` — tiny X.509 generator for the enterprise AP certificate.

Explicitly disabled: LuCI, uhttpd, Python and `wpad-openssl`.

## Build

The build runs as a non-root user in an Ubuntu 22.04 container (OpenWrt
refuses to build as root):

```sh
/opt/container-manager.sh create owrt --image docker.io/library/ubuntu:22.04 \
  --cpus 4 --memory 10g --volume /var/roothome/.t3/projects:/work:z \
  --important --purpose "OpenWrt 21.02.1 MK7 firmware build"

/opt/container-manager.sh exec owrt -- sh -lc '
  export DEBIAN_FRONTEND=noninteractive
  apt-get update -qq && apt-get install -y -qq build-essential gawk git gettext \
    libncurses5-dev libssl-dev python3 python3-distutils python3-setuptools \
    rsync unzip wget zlib1g-dev file bison flex bc subversion libelf-dev \
    ca-certificates curl swig liblzma-dev libbz2-dev time'

/opt/container-manager.sh exec owrt -- sh -lc '
  useradd -m builder 2>/dev/null || true
  su builder -c "cd /work/openwrt-mk7 && git clone --branch v21.02.1 --depth 1 \
    https://github.com/openwrt/openwrt.git src &&
    cd src && ./scripts/feeds update -a && ./scripts/feeds install -a"'
```

Stage the package, apply the two build-tree changes, seed the config and
build:

```sh
/opt/container-manager.sh exec owrt -- sh -lc '
  /work/mk7oss/firmware/sync-package.sh &&
  /work/mk7oss/firmware/apply-patches.sh &&
  su builder -c "cd /work/openwrt-mk7/src &&
    cp /work/mk7oss/firmware/seed.config .config &&
    make defconfig && make -j4"'
```

Output:

```
bin/targets/ramips/mt76x8/openwrt-ramips-mt76x8-hak5_wifi-pineapple-mk7-squashfs-sysupgrade.bin
```

### Build-tree changes

`apply-patches.sh` makes two changes:

1. **fstools** — upstream 21.02 fstools refuses to use the eMMC as extroot
   when the squashfs root UUID changes, which happens on every firmware
   build. The patch refreshes the UUID marker and keeps using the eMMC
   overlay, matching the vendor firmware. Without it a new image boots with
   a volatile tmpfs overlay.
2. **Kernel config** — `CONFIG_BRIDGE_NETFILTER=y`, which selects
   `SKB_EXTENSIONS`. The official `mac80211_hwsim` module used by MK7Emu
   needs `__skb_ext_put`; this also matches the vendor kernel. The firmware
   itself does not include hwsim.

## OTA updates

Settings → Advanced → Firmware checks GitHub Releases in the
`Epickitrolaz/mk7oss` repository:

* **Stable** selects the newest non-prerelease release with a
  `*sysupgrade.bin` asset.
* **Alpha** selects the newest prerelease with a `*sysupgrade.bin` asset.
* The release body must contain a `SHA256: <hex>` line. The OTA client
  downloads the asset, verifies its size and SHA256, then runs
  `sysupgrade -n`.
* If no matching release exists (currently Stable), refresh returns
  `available: false` and the UI shows "No firmware available".
* The feed URL can be overridden for local testing with
  `/etc/pineapple/update_url`.

Client-mode internet uplink uses the `wlan2` client interface, `wcli` DHCP,
and the WAN firewall zone. `allow_egress` is enabled by default and
`/etc/pineapple/apply-egress.sh` adds `wcli` to the WAN zone with masq/mtu_fix.
OTA needs working uplink DNS/routing.

Releases are published with:

```sh
gh release create vX.Y.Z-alpha.N --prerelease \
  --title "MK7OSS X.Y.Z Alpha N" --notes-file notes.md \
  firmware/out/MK7OSS-2.1.3-mk7-sysupgrade.bin
```

## Runtime defaults

`/etc/init.d/mk7oss-defaults` (START=19, shipped with an rc.d symlink) runs on
every boot, before network/wpad, and enforces:

* `172.16.42.1/24` on the Ethernet bridge;
* DHCP server range and the `wcli` client interface;
* hostname and `/root/handshakes`;
* the vendor root password (`hak5pineapple`) if none is set;
* a generated wireless config only when `/etc/config/wireless` is missing.

It is idempotent and only commits UCI when something changed. Running it from
an init script instead of relying only on `uci-defaults` is important because
the eMMC overlay survives upgrades and its whiteouts can hide new
`/etc/uci-defaults` scripts from a freshly flashed squashfs.

The package also ships `/etc/config/fstab` so preinit mounts the whole eMMC
as extroot on the very first boot, and `/etc/pineapple/diagnostics.sh`, which
backs the UI's diagnostics panel.

The UI theme is stored on the device as the UCI option
`system.@system[0].mk7oss_theme` and exposed through
`GET/PUT /api/settings/ui/theme` (GET is public so the login screen can be
themed, PUT requires authentication).

## Emulator testing

OpenWrt 21.02.1's official `mac80211_hwsim` package crashes against this
kernel build, so build a matching module and put it only in the emulator
eMMC:

```sh
/opt/container-manager.sh exec owrt -- sh -lc '/work/mk7oss/firmware/build-hwsim.sh'
firmware/prepare-emulator-emmc.sh
firmware/flash-emulator.sh firmware/out/openwrt-...-sysupgrade.bin
```

`prepare-emulator-emmc.sh` creates a clean 2 GiB eMMC with the vendor
password, the matching hwsim module, a three-radio init script and the hwsim
wireless configuration. No MK7OSS files are placed in the overlay, so the
image under test is the one in SPI flash. Stop the emulator before running it.

## Real hardware

Recommended path from stock 2.1.3:

1. Keep the Hak5 recovery image (`firmware/mk7_recovery_1.0.1.bin`) available.
2. Copy the sysupgrade image to the device and run `sysupgrade -n <image>`
   (or flash through the stock UI).
3. First boot mounts the existing eMMC as `/overlay`, applies
   `172.16.42.1` and starts `mk7d` on port 1471.

This exact path (stock 2.1.3 → MK7OSS image via `sysupgrade -n`) was tested in
MK7Emu. See [testing.md](testing.md) for results and known gaps.
