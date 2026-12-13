# WiFi Pineapple Mark VII — software notes

## Base system

The official firmware is an **OpenWrt 21.02.1** (`r16325-88151b8303`,
`ramips/mt76x8`, `mipsel_24kc`) image with a Linux **5.4.154** kernel and musl
1.1.24. Everything OpenWrt provides is untouched by this project:

* `procd`/`rc.common` service supervision
* `ubus` + `uci` configuration
* `netifd`, `dnsmasq`, `firewall4`/`fw3`, `odhcpd`
* `hostapd`/`wpad` (AP + supplicant), `iw`, `iwinfo`
* `opkg` packaging, `busybox`, `dropbear`/`openssh`, `curl`, `openssl`

## Hak5 userspace inventory (2.1.3)

| Path | What it is |
| --- | --- |
| `/pineapple/pineapple` | 10.0 MB stripped Go server: HTTP API, Angular host, module runtime, jobs, notifications, reverse proxy, Bolt + SQLite state |
| `/pineapple/ui/` | Angular 12 production bundle (main/polyfills/runtime/styles, service worker) |
| `/pineapple/pineapple.db` | SQLite: users, SSID pool, tokens |
| `/usr/sbin/pineapd` | 280 KB C++ PineAP engine (raw 802.11 capture/injection, filters, handshakes) |
| `/usr/sbin/pineapd_wrapper` | shell wrapper: renders `/tmp/pineap.conf` from UCI, ensures a monitor VIF, starts `pineapd` |
| `/usr/bin/LEDMK7` | small C helper that talks to the LED MCU over `/dev/ttyS0` |
| `/usr/lib/pineapple/pineapple/` | Python 3 module SDK (`Module`, jobs, notifications, uci/command helpers) |
| `/etc/init.d/{pineapple,pineapd,led,...}` | procd services |
| `/etc/config/pineap` | PineAP settings (autostart, karma, beacon responses, filters, paths, channel, interface) |
| `/etc/pineapple/*` | version, changelog, OUI table, button script, campaigns, diagnostics, `setup_required` flag |
| `/root/{recon.db,log.db,handshakes/}` | recon database, PineAP event log, captured handshakes |
| `/etc/pineapple/{pineapple,filters,previous_clients,pineape}.db` | SQLite state |

The Go binary is built with `gorilla/mux`, `gorilla/websocket`,
`mattn/go-sqlite3`, `hak5/bolt`, `creack/pty` and `shirou/gopsutil`. Its routes
and the Angular client together define the public API (`docs/api.md`).

### `pineapd` protocol

Stock `pineapd` exposes a unix socket at `/var/run/pineapd.sock` and is driven
by `pineap` CLI and the Go server. Its SQLite schema (visible in the binary)
is the reference for the recon/handshake tables reimplemented here:

```
aps(scan_id, ssid, bssid, encryption, hidden, channel, signal, wps,
    first_seen, last_seen, probes, mfp, record_hash,
    PRIMARY KEY(scan_id, ssid, bssid))
clients(scan_id, mac, bssid, first_seen, last_seen,
        broadcast_probes, direct_probes, record_hash, PRIMARY KEY(scan_id, mac))
handshakes(scan_id, bssid, client, part_mask, beacon,
           PRIMARY KEY(scan_id, bssid, part_mask))
tagged_parameters(scan_id, bssid, tag_number, tag_length, tag_data,
                  tag_id, tag_hash, updated_at, update_count, PRIMARY KEY(...))
log(log_type, mac, ssid, dups, created_at, updated_at)
ssids(ssid UNIQUE, new_ssid, created_at, updated_at, user_created)
```

The `encryption` column is a bitmask:

| bit | meaning |
| --- | --- |
| 1 | WEP |
| 2 | WPA |
| 3 | WPA2 |
| 4 | WPA3 |
| 33 | 802.1X enterprise |
| 34 | PSK |
| 35–38 | FT / SHA-256 AKM variants |

This matches the Angular `encPipe` exactly, so the same numbers are emitted by
MK7OSS.

## Firmware releases and downloads

Hak5 publishes every Mark VII firmware through
`https://downloads.hak5.org/api/devices/wifipineapplemk7`:

* 35 manifest entries / **33 unique firmware images**, 1.0.0 (2020-09) through
  2.1.3 (2022-10), plus beta builds
* a recovery image, `mk7_recovery_1.0.1.bin`
* the `wp7.sh` connector script

Each firmware URL redirects to Google Cloud Storage and is checksummed
(SHA-256) in the manifest. `tools/fetch-hak5.sh` downloads and verifies all of
them (≈750 MB). The images are uImage + squashfs, 21–25 MB each, and can be
inspected with `binwalk`, `unsquashfs` and the emulator's flash builder.

Hak5 also publishes the Mark VII source/software on GitHub:

| Repository | Contents |
| --- | --- |
| `hak5/pineapple-modules` | official MK7 modules (Evil Portal, WpaSec, MTR, DenyIP, …) |
| `hak5/pineapple-community-packages` | MK7 community opkg packages |
| `hak5/mk7-docs` | developer/REST/Python SDK documentation |
| `hak5/libwifi` | C 802.11 frame generation/parsing library |

`tools/fetch-hak5.sh` downloads these into `software/` alongside the images.

## Boot chain

```
Boot ROM → U-Boot (SPI) → sf probe/read → bootm uImage (LZMA, kernel 5.4.154)
  → squashfs rootfs on /dev/mtdblock5 → procd
    → network (br-lan 172.16.42.1) → Hak5 services (pineapple, pineapd)
```

`bootargs` (factory U-Boot environment at SPI `0x30000`):

```
console=ttyS0,57600 mem=256M root=/dev/mtdblock5 rootfstype=squashfs,jffs2 rootwait
```

## Stock services and ports

| Port | Service |
| --- | --- |
| 1471/tcp | Pineapple HTTP API + Angular UI |
| 22/tcp | SSH (not enabled in the factory overlay until configured) |
| 53/udp | dnsmasq |
| 67/udp | DHCP on `br-lan` |

Default credentials: `root` / `hak5pineapple`. Factory APs:
`Pineapple_Open` (open), `Pineapple_0000` (WPA2, `pineapplesareyummy`),
`PineAP_WPA` and `PineAP_Enterprise` (disabled by default).

## API characteristics worth preserving

* `GET` requests authenticate with the `AUTH_<ServerId>` cookie that the
  Angular client derives from the login token; `POST/PUT/DELETE` also accept
  the same token.
* The token is `base64(json).base64(hmac-sha256)` where the JSON payload is
  `{"User","Expiry","ServerId"}`.
* Most responses use `text/json`, no-cache headers, and `null` for empty
  collections (not `[]`).
* `/api/pineap/clients/count` returns a **JSON string** (`"0"`), and
  `/api/pineap/ssids` returns a single newline-separated string, not an array.
* The 5 GHz variants (`.../ap/*5`, `/api/pineap/enterprise/settings5`) return
  HTTP 500 `{"error":"Not valid on this platform"}` on the standard MK7.
* The stock server serves pre-compressed Angular assets with
  `Content-Encoding: gzip`; it does not use TLS.

These quirks are reproduced by MK7OSS and asserted by the test suites.
