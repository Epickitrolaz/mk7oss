# MK7OSS architecture

## Goals

1. **Drop-in**: boot on the official MK7 firmware and serve the same API the
   stock Angular client (and third-party modules) expects.
2. **Small**: one statically linked mipsel binary, no interpreter, no
   framework, no runtime package manager, a few MB of RAM.
3. **Transparent**: every state change goes through the same OpenWrt
   primitives the stock firmware uses (`uci`, `iw`, `hostapd_cli`, `ubus`,
   `procd`, `/sys`), so the result is debuggable with standard tools.
4. **Reversible**: nothing in SPI flash is modified; the replacement lives in
   the eMMC overlay and the stock services can be re-enabled at any time.

## Process model

One binary, several personalities selected by `argv[0]` or a flag:

```
/usr/sbin/mk7d      HTTP control plane           (thread per connection)
/usr/sbin/pineapd   PineAP engine                (capture thread + command socket)
/usr/bin/mk7        CLI client                   (HTTP over loopback)
/usr/bin/pineapple  CLI alias
mk7d --sniff IFACE  diagnostic radiotap/802.11 dumper
mk7d --mock         test mode: no privileged operations
```

`mk7d` and `pineapd` share the SQLite store, UCI parser, Wi-Fi parser and
configuration model. `pineapd` is a separate process so a capture crash cannot
take down the API, and so `procd` can restart each independently.

## Control plane

```
client ──HTTP──► accept loop ──► thread ──► route table ──► handler
                                             │
                          ┌──────────────────┼────────────────────┐
                          ▼                  ▼                    ▼
                    UCI files          SQLite store          system tools
                  /etc/config/*     store.db, recon.db     iw, uci, ubus,
                                                            hostapd_cli, opkg
```

* **HTTP**: hand-written HTTP/1.1 with keep-alive, chunked request bodies,
  multipart uploads, `Expect: 100-continue`, SSE and WebSocket upgrade.
  Requests are dispatched from a static table of `(method, pattern, handler,
  auth)`; patterns support `{param}` segments.
* **Auth**: signed tokens and md5-crypt users (`/etc/pineapple/mk7oss/users`),
  mirrored into `/etc/shadow` so console and SSH accept the same password.
  The HMAC key and `ServerId` live in `/etc/pineapple/mk7oss/server.json`, so
  sessions survive restarts.
* **JSON**: an in-tree parser/emitter (`src/json.c`), no external dependency.
* **UCI**: an in-tree reader/writer that preserves file order and quoting and
  addresses sections by name, `type[index]` or `@type[index]`.
* **Storage**: SQLite 3.50 amalgamation compiled into the binary. Two
  databases: `store.db` (notifications, SSID pool, filters, previous clients,
  campaigns, settings) and the stock-compatible `/root/recon.db`.
  A corrupt database is renamed to `*.corrupt-<ts>` and recreated.
* **System glue**: `sys.c`-style helpers in `sysutil.c` wrap `iw`, `uci`,
  `ubus`, `hostapd_cli`, `ifconfig`, `route`, `lsusb`, `opkg` and `/sys`.

The UI is a React 19 + TypeScript + Vite single-page app in `web/`, built into
`ui/` and installed at `/usr/share/mk7oss/ui`. It recreates the stock Material
layout and workflows, uses React Router for clean paths, and talks to the same
`/api` surface. Charts use Chart.js, matching the stock visualisation engine.

## PineAP engine

```
monitor VIF ──AF_PACKET──► parser ──► client table (mutex)
                              │            │
                              │            ├─► store.db  (prev clients, SSIDs)
                              │            └─► /var/log/pineap.log (JSON lines)
                              ├─► probe response / beacon injection (radiotap)
                              ├─► deauth injection
                              └─► EAPOL → pcap + handshakes
```

* Creates/brings up the monitor interface, sets its channel from the live AP
  (`iw dev wlan0 info`) or `pineap.ap_channel`.
* Injects with a radiotap header carrying flags, rate **and channel**; the
  channel field is required for `mac80211_hwsim` (and harmless on hardware).
* Impersonation BSSIDs are derived from a hash of the SSID, so a given pool
  entry always has the same BSSID.
* The command socket is newline-delimited JSON
  (`{"cmd":..., "args":{...}}`) with commands for status, clients, SSID pool,
  filters, deauth, kick, handshake start/stop/status, config reload and stop.
* EAPOL capture writes a standard pcap (radiotap + linktype 127), tracks the
  M1–M4 bitmask, writes a `.json` sidecar with BSSID/client/mask, and records
  the handshake in `/root/recon.db`.

## Recon engine

A single worker thread per scan:

1. resolve the monitor interface (create it if missing), bring it up;
2. hop channels for the requested band (2.4, 5 or both) every 280 ms;
3. parse every received frame, skipping retries and malformed radiotap;
4. upsert APs (SSID/BSSID/channel/RSSI/security/WPS/MFP), clients
   (broadcast/direct probes, association), and SSIDs in the pool;
5. every 2.5 s update counts and progress;
6. on stop/duration, finalize the scan row and mark it idle.

Scan IDs start at 0 like stock. The stock database layout is used when present
(`PRIMARY KEY(scan_id, ssid, bssid)`), otherwise the reimplementation's layout
is created; a schema-agnostic `INSERT OR REPLACE` fallback bridges both.

## Security and failure behaviour

* Every `/api/*` route except login/setup/status-probe requires a valid token.
  Cookies and bearer tokens are both accepted.
* Uploads are capped (64 MiB request body) and firmware files are staged in
  `/tmp/webupgrade.bin` before `sysupgrade`.
* Path traversal is rejected in static serving and campaign/module names.
* Sessions are stateless; no server-side session table is needed.
* `SIGTERM` sets a stop flag, the accept loop exits, databases are closed.
* Oversized files or directories passed to `read_file` are refused instead of
  allocating a 2 GiB buffer (a real bug found and fixed during emulator
  testing).

## Why C and why one binary

The MT7628 is a 575 MHz single-core MIPS CPU with 256 MiB RAM. The stock Go
server needs ~10 MB of text plus a Go runtime heap; the Angular bundle is
another 1.8 MB. MK7OSS's binary is ~1.2 MB including SQLite and the web UI is
~30 KB. The control plane idles around 1.5 MB RSS and a few percent CPU, which
leaves the radio and packet paths the memory they need. C also produces a
single static musl binary with no package dependencies beyond the base system,
which keeps the overlay small and the deployment mechanical.
