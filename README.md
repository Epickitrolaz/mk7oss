# MK7OSS — a lightweight reimplementation of the WiFi Pineapple MK7 firmware

MK7OSS replaces the Hak5 Mark VII userspace — the Go control-plane server, the
C++ PineAP engine, the LED helper, the web UI and the init glue — with a single
small C binary and an original dependency-free web UI. It runs on the stock
OpenWrt 21.02 base that ships in the official firmware, so the device keeps its
kernel, drivers, radio stack, `procd`, `ubus` and `uci`; everything Hak5 wrote
above that line is reimplemented here.

| | Stock 2.1.3 | MK7OSS |
| --- | --- | --- |
| Control plane | `/pineapple/pineapple`, 10.0 MB static Go | `mk7d`, ~1.2 MB static C |
| PineAP engine | `pineapd`, 280 KB C++ | `pineapd` (same binary, `--pineapd`) |
| Web UI | 1.8 MB Angular bundle | React 19 + TypeScript recreation, same layout and workflows |
| Auth | HMAC-signed token + `AUTH_<id>` cookie | same wire format, own implementation |
| Data | Bolt + SQLite | SQLite (public-domain amalgamation, compiled in) |
| State | UCI + `/etc/pineapple` + `/root` | same paths and file formats |

The result is a drop-in userspace that speaks the stock HTTP API, drives the
same radios through `iw`/`hostapd`/`cfg80211`, and boots on the official
firmware image. It was developed and verified against the
[MK7Emu](https://github.com/Epickitrolaz/mk7emu) hardware emulator, whose
console hosts the same UI build at `/pineapple/`.

![Dashboard](docs/screenshot-dashboard.png)

## What is implemented

**Control plane (`mk7d`)**

* HTTP/1.1 server on `:1471` with keep-alive, static UI, SSE log streams and
  WebSocket support, one thread per connection.
* Signed session tokens in the stock format (base64 JSON payload + HMAC-SHA256,
  `AUTH_<serverid>` cookie and `Authorization: Bearer`), md5-crypt users that
  are kept in sync with `/etc/shadow`.
* All `/api/setup*`, `/api/status`, `/api/device`, `/api/login`, reboot,
  dashboard cards/news, OUI lookup, diagnostics, firmware upload/apply,
  developer info and log-stream endpoints.
* Full `/api/settings/*` surface: LEDs, button script, timezone/time sync,
  resources, USB, users, hostname, management firewall, Cloud C2 enrollment,
  interfaces, routes, egress/NAT, client mode (scan/connect/status), recon
  interface, and the four 2.4 GHz access points (open, management, evil WPA,
  evil enterprise) plus the 5 GHz endpoints that the standard MK7 rejects.
* Full `/api/pineap/*` surface: settings, summary, SSID pool, client/SSID
  filters, live clients, kick, previous clients, handshake capture and listing,
  deauth, enterprise settings/certificates.
* Full `/api/recon/*` surface: start/stop/status, scan list, paginated AP and
  client tables, summary aggregation, tag lookup, JSON download, delete.
* Notifications and campaigns.

**PineAP engine (`pineapd`)**

* Raw `AF_PACKET` capture on the monitor interface, radiotap and 802.11
  management/data parsing, channel management and monitor VIF creation.
* Client tracking (broadcast/direct probes, association state, RSSI), SSID
  capture, previous-client history.
* Karma-mode probe responses and periodic beacon broadcasting for the SSID
  pool, with stable per-SSID BSSIDs; 802.11 injection through mac80211.
* Deauthentication of APs and individual clients.
* EAPOL handshake capture to pcap, message-number tracking (M1–M4), sidecar
  metadata and SQLite handshake records.

**Recon engine**

* Channel-hopping scan over 2.4 GHz, 5 GHz or both, driven from the same
  monitor interface.
* Beacon/probe-response parsing into SSIDs, BSSIDs, channels, RSSI, WPA/WPA2/
  WPA3/enterprise/WEP bitmask, WPS and MFP flags.
* Probe/association/data frame client tracking, scan summaries and pagination.
* Stock-compatible SQLite tables (`aps`, `clients`, `handshakes`,
  `tagged_parameters`, `scans`), including a compatibility path for the
  original `PRIMARY KEY(scan_id, ssid, bssid)` layout.

**Everything else**

* `mk7`/`pineapple` CLI (`status`, `clients`, `pineap`, `ssid`, `recon`,
  `reboot`).
* `mk7d --sniff <iface>` diagnostic packet dumper.
* `procd` init scripts, first-boot UCI defaults, diagnostics bundle.
* Original React 19 + TypeScript UI that recreates the stock interface in
  layout, styling and workflows: login, setup wizard, dashboard, recon,
  PineAP sections, clients, filters, campaigns, logging and settings.
  Source lives in `web/`, the production build is installed as `ui/`.
* Dark mode persisted on the device (UCI), not in a browser cookie; the
  preference applies to the login and setup screens too.
* Responsive phone layout with bottom navigation, scrollable tables and
  touch-sized controls, plus a centred wide-screen layout for large monitors.
* Hak5-only options such as Cloud C2 are not exposed in the UI.
* Bottom-docked, resizable root shell with independent PTY tabs and a mobile
  key bar (Ctrl, Esc, Tab, arrows, ^C, ^D, Enter).
* OTA updates from **Stable** and **Alpha** channels, with SHA256 verification
  and automatic sysupgrade; client-mode uplink with NAT for internet access.

## Build

Both builds compile the SQLite amalgamation from `vendor/` and need only a C
compiler:

```sh
make host        # native binary for tests       -> build/mk7d
make web-build   # React UI                     -> ui/
make test        # integration suite (mock mode)
make device      # mipsel static binary          -> build/mk7d.mips
```

The device build uses a musl **soft-float** mipsel cross compiler (the
MT7628AN in the MK7 has no FPU):

```sh
curl -O https://musl.cc/mipsel-linux-muslsf-cross.tgz
tar xzf mipsel-linux-muslsf-cross.tgz -C /opt
make device CROSS=/opt/mipsel-linux-muslsf-cross/bin/mipsel-linux-muslsf-
```

## Install on a device

```sh
make install DESTDIR=/tmp/stage     # binary, CLI symlinks, UI, init scripts
```

On the device, install `mk7d` and symlink the multi-call names, then disable
the stock services and enable ours:

```sh
install -m755 mk7d.mips /usr/sbin/mk7d
ln -sf /usr/sbin/mk7d /usr/sbin/pineapd
ln -sf /usr/sbin/mk7d /usr/bin/mk7
ln -sf /usr/sbin/mk7d /usr/bin/pineapple
mkdir -p /usr/share/mk7oss/ui && cp ui/* /usr/share/mk7oss/ui/
cp init/mk7d init/pineapd /etc/init.d/
rm -f /etc/rc.d/S99pineapple /etc/rc.d/S99pineapd
/etc/init.d/mk7d enable && /etc/init.d/pineapd enable
/etc/init.d/mk7d start && /etc/init.d/pineapd start
```

`tools/deploy-emulator.sh` automates this over SSH for a running MK7Emu guest.
Nothing in the SPI flash is modified; the stock squashfs stays byte-identical
and the replacement lives in the eMMC overlay.

## Full firmware image

`firmware/` builds a complete OpenWrt 21.02.1 image from source for the
official `hak5_wifi-pineapple-mk7` profile with MK7OSS as the userspace:

* 6.3 MB sysupgrade image (stock 2.1.3: 24.9 MB)
* Linux 5.4.154, squashfs rootfs, whole eMMC mounted as `/overlay`
* React UI served by `mk7d`, no LuCI/Python/Hak5 application
* tested in MK7Emu, including a stock 2.1.3 -> MK7OSS `sysupgrade`
  (133/133 device checks)

Build, flash and hardware notes are in [docs/firmware.md](docs/firmware.md).

## Testing

* `test/run.sh` boots `mk7d --mock` on a temporary root and runs 90+ assertions
  covering auth, setup, settings, PineAP, recon, notifications, campaigns and
  the UI routes.
* `tools/capture-golden.py` captures the stock API responses from a live
  device into `test/golden/stock/`; `test/device_test.py` exercises the same
  surface against a device and compares shapes.
* The emulator run used a real mac80211_hwsim AP and station: recon found the
  beacons, PineAP captured the association, injected an SSID-pool beacon that
  a scan discovered, deauthenticated the station and captured a full EAPOL
  handshake to pcap. See [docs/testing.md](docs/testing.md).

## Layout

```
web/        React + TypeScript UI source
ui/         built UI served by mk7d
src/        mk7d, pineapd, CLI, HTTP/JSON/UCI/SQLite/Wi-Fi libraries
init/       procd services, uci-defaults, diagnostics
vendor/     SQLite amalgamation (public domain)
tools/      firmware fetcher, golden capture, emulator deploy
test/       host integration suite, device suite, golden responses
docs/       research, architecture, API and test notes
```

## Licensing and trademarks

MK7OSS is licensed under the GPL-2.0-or-later. SQLite is public domain. Hak5
firmware images are **not** included; `tools/fetch-hak5.sh` downloads them from
Hak5's public portal under Hak5's own terms. “WiFi Pineapple” and “Hak5” are
trademarks of Hak5 LLC; this project is an independent reimplementation and is
not affiliated with or endorsed by Hak5.
