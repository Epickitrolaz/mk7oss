# Testing MK7OSS in MK7Emu

All verification ran against [MK7Emu](https://github.com/Epickitrolaz/mk7emu),
which boots the official, unmodified Hak5 2.1.3 firmware on an emulated
MT7628AN board (`build/mk7d.mips` was copied in at runtime; SPI flash stayed
byte-identical).

## 1. Host integration suite

```sh
make host && ./test/run.sh
```

`mk7d --mock` runs on a throw-away root with the device's UCI files. The suite
has 90+ assertions: login/token format, setup state machine, every settings
group, AP read/write, the full PineAP surface (including base64 SSIDs and
newline filter lists), notifications, campaigns, recon start/status/summary/AP
and client paging, campaigns and static UI delivery.

Result: **all checks passed**.

## 2. Golden comparison against stock firmware

Before replacing the stock userspace, every GET endpoint the Angular client
uses was captured from the running 2.1.3 firmware:

```sh
tools/capture-golden.py --base http://172.16.42.1:1471 \
    --out test/golden/stock
```

The captures in `test/golden/stock/` record status codes and response bodies.
The device suite re-checks the same endpoints on MK7OSS and verifies that all
top-level keys from the stock response still exist.

Notable stock behaviours confirmed and reproduced:

| Endpoint | Stock | MK7OSS |
| --- | --- | --- |
| `/api/pineap/clients/count` | `"0"` (string) | `"0"` |
| `/api/pineap/ssids` | `{"ssids":""}` | same |
| `/api/pineap/clients` (empty) | `null` | `null` |
| `/api/settings/networking/ap/open5` | 500 `Not valid on this platform` | same |
| `/api/setupLocal` after setup | 500 `stat .../setup_required` | same |
| `/api/recon/scans` (empty) | `null` | `null` |
| `/api/recon/scans/{id}/summary` | channels/encryption/num* keys | same |
| token cookie | `AUTH_<ServerId>=<b64>.<hmac>` | same format |

## 3. Live acceptance run

With MK7OSS deployed and serving `:1471`:

```sh
python3 test/device_test.py --base http://172.16.42.1:1471 \
    --band 1 --scan-time 8
```

Result: **132/132 checks passed**, including a real 5 GHz recon scan on the
emulated radios:

```
scan start, scan finished, scan listed
summary channels / encryption / numAps / numClients
AP page: found 3 APs; first: ErilTwin 02:52:86:e2:f9:2f ch 36 enc 2
```

The three APs were the two stock management/open APs plus an SSID-pool beacon
injected by `mk7d`'s PineAP engine, which the recon parser then discovered —
an end-to-end validation of capture, injection and parsing in one scan.

## 4. Radio path tests

The emulator replaces the physical MACs with `mac80211_hwsim`. That is enough
to exercise the real mac80211 paths:

1. **Association.** `wpa_supplicant` on `wlan2` associated to the emulated
   management AP (`02:00:00:00:00:01`, WPA2, `pineapplesareyummy`). The
   kernel logged authenticate/associate/assoc-resp and the station received
   traffic.
2. **Client tracking.** `/api/pineap/clients` then returned
   `{"client_mac":"02:00:00:00:02:00","client_bssid":"02:00:00:00:00:01",
   "associated":true,"signal":-27,...}` — the PineAP capture path saw the
   probe/association frames.
3. **Beacon injection.** Enabling `broadcast_ssid_pool` with an SSID in the
   pool made `iw dev wlan2 scan` report the impersonated SSID on channel 36,
   proving radiotap injection through mac80211 works.
4. **Deauthentication.** `POST /api/pineap/deauth/client` caused the station
   to deauthenticate and immediately re-associate (the kernel log shows the
   new authentication), as expected with an auto-reconnecting supplicant.
5. **Handshake capture.** Starting a capture for the management BSSID and
   reconnecting the station produced a 2.2 KB pcap in `/root/handshakes/`, a
   full M1–M4 mask (15), and this API entry:

```json
{"mac":"02:00:00:00:00:01","client":"02:00:00:00:02:00",
 "type":"full","part_mask":15,"extension":"pcap",
 "location":"/root/handshakes/02:00:00:00:00:01_Pineapple_0000.pcap"}
```

## 5. Web UI

The React UI is served by the device at `/` and by the MK7Emu management
console at `/pineapple/` (the console serves the build locally and proxies
`/pineapple/api/*` to the device). Both mounts were exercised in headless
Chromium through Playwright:

* login → dashboard rendered device model, CPU/memory, AP state and SSID pool
* recon → started a scan through the UI (POST `/api/recon/start`), showed
  progress, listed scans and the AP table with SSID/BSSID/channel/signal/security
* PineAP, clients, filters, campaigns and settings pages rendered from
  the live API with no console errors

![Login](screenshot-login.png)

![Recon page](screenshot-recon.png)

## 6. Reboot persistence

The replacement userspace was installed into the eMMC overlay, the stock
`S99pineapple`/`S99pineapd` rc links removed and `S99mk7d`/`S98pineapd`
enabled, then the guest was rebooted through the API. The device came back
with `mk7d` serving `:1471` and the full suite passed again (**132/132**)
without any manual step. SPI flash contents were unchanged.

## 7. Issues found and fixed during emulator testing

Testing on the real firmware base surfaced bugs that host tests could not:

* **2 GiB allocation on `/`**: static serving built a path ending in `/`
  (the UI directory) and `read_file` trusted `ftell`; the directory reported
  `LONG_MAX`. Fixed by refusing directories/oversized files and mapping `/` to
  `index.html`. This crashed the server whenever a browser opened the UI root.
* **No frames captured**: the monitor VIF was down after `wifi reload`; the
  engine now brings it up and sets the channel before opening the socket.
* **No injection**: `mac80211_hwsim` drops monitor TX without a radiotap
  channel field. The injector now emits flags + rate + channel.
* **Beacon parsing**: the fixed-field offset for beacons/probe responses was
  4 bytes instead of 12, producing empty SSIDs and wrong privacy bits.
* **Stock recon schema**: the stock `aps` table has `PRIMARY KEY(scan_id,
  ssid, bssid)`, which rejects the reimplementation's `ON CONFLICT` target.
  Added a schema-agnostic `INSERT OR REPLACE` fallback.
* **Duplicate BSSIDs**: two APs shipped with `02:00:00:00:00:00`, which makes
  hostapd refuse to start. Setup now assigns distinct management BSSIDs.
* **CPU gauge**: the first `/proc/stat` sample reported 100%; it now returns
  0% until a baseline exists.

## 8. Reproducing

```sh
# host
make test

# emulator (MK7Emu guest reachable at 172.16.42.1, root/hak5pineapple)
tools/deploy-emulator.sh
python3 test/device_test.py --band 1 --scan-time 10

# restore stock userspace
tools/deploy-emulator.sh --restore
```

## 9. Source-built firmware image

The OpenWrt 21.02.1 image built from `firmware/` (see
[firmware.md](firmware.md)) was booted and tested in MK7Emu:

* **Size**: 6.3 MB sysupgrade image (stock 2.1.3: 24.9 MB).
* **Boot**: kernel 5.4.154, squashfs rootfs, eMMC at `/mmcblk0` mounted as
  extroot on `/overlay` (1.9 GiB).
* **Network**: management bridge `172.16.42.1/24`, DHCP/DNS up, SSH with the
  vendor password `hak5pineapple`.
* **Services**: `mk7d` and `pineapd` running from the image; React UI served
  at `/pineapple/`.
* **Radios**: three hwsim radios (`wlan0` APs, `wlan1` monitor, `wlan2`
  client).
* **Acceptance suite**: `python3 test/device_test.py --band 1 --scan-time 8`
  → **133/133 checks passed**.
* **Reboot**: network, services, radios and the eMMC overlay survive a full
  reboot.
* **Upgrade path**: booted stock 2.1.3, transferred the image, ran
  `sysupgrade -n`, and the device came back on the new image with
  `172.16.42.1`, the UI on 1471 and the eMMC overlay intact. The suite then
  passed **133/133** again.

Issues found and fixed while bringing up the source image:

* **fstools extroot UUID** — upstream 21.02 fstools rejected the eMMC after
  the squashfs UUID changed and fell back to tmpfs. Patched to refresh the
  marker (vendor behaviour). See
  `firmware/patches/100-fstools-refresh-extroot-uuid.patch`.
* **Kernel module exports** — `CONFIG_STRIP_KERNEL_EXPORTS` removed symbols
  needed by mac80211/hwsim. Disabled.
* **`__skb_ext_put` missing** — enabled `CONFIG_BRIDGE_NETFILTER`, which
  selects `CONFIG_SKB_EXTENSIONS`.
* **Official hwsim crashes** — the stock 21.02.1 `mac80211_hwsim.ko` is built
  against a different kernel configuration and panics. Emulator testing uses
  a module built from the same tree (`firmware/build-hwsim.sh`); it is not in
  the firmware image.
* **Overlay whiteouts hid uci-defaults** — after a reflash, deleted scripts in
  the persistent overlay hid the new `/etc/uci-defaults`. Management defaults
  moved to an idempotent `/etc/init.d/mk7oss-defaults` with a shipped rc.d
  symlink.
* **Debugfs writes lost to journal replay** — injecting emulator-only files
  requires `e2fsck -fy` before `debugfs -w`; the provisioning script does
  this.

Not tested on physical hardware yet. The remaining hardware-only risks are
the MT7603 calibration/MAC from the factory partition and USB radio
enumeration; the image keeps the official DTS and `kmod-mt7603`,
`kmod-mt7601u`, `kmod-mt76x2u` drivers for those.

## 10. UI refresh

The React UI was reworked and verified in a local `mk7d --mock` instance with
Playwright at desktop (1440×900 and 2560×1440) and phone (390×844) sizes:

* **Dark mode**: toolbar switch and Settings → Appearance toggle. The choice
  is stored in UCI (`system.mk7oss_theme`) through
  `GET/PUT /api/settings/ui/theme`; there is no theme cookie. The UI fetches
  the device value before painting, so the login and setup screens open in the
  saved theme. Reloading after switching returned `dark`, and the API read
  back the same value.
* **Notifications**: the activity banner now uses the notification's
  `displayed` flag. Showing it writes `displayed=1` on the device and a
  dismissal marks it read; the banner no longer reappears on the next poll or
  after a reload. (`PUT /api/notifications/{id}/displayed` previously matched
  the read action because the route has no second path parameter; fixed.)
* **Login/setup logo**: the login logo is centred with a flex wrapper and the
  setup wizard has a centred logo above its card. Measured centres match the
  card centre exactly.
* **Mobile**: below 760 px the side navigation becomes a fixed bottom bar,
  the toolbar brand text hides, card padding shrinks, page tabs scroll
  horizontally, dialogs and tables stay inside the viewport, and the document
  has no horizontal overflow (`scrollWidth == innerWidth` at 390 px).
* **Large displays**: page content is capped at 1900 px and centred, with
  wider grid spacing and larger metrics above 1600 px.
* **Hak5 options**: Cloud C2 was removed from Networking and Advanced, and
  the remaining documentation links point at the MK7OSS project instead of
  Hak5.
* **Icons**: several newer Material Icons ligatures (`dark_mode`,
  `light_mode`, `terminal`, `menu_book`, `logout`, `radar`, `grid_view`) are
  not in the bundled icon font and rendered as text/blank. They were replaced
  with glyphs present in the font (sun/moon, code, library, exit, antenna,
  dashboard), so every toolbar and menu icon now measures one glyph.
* **Diagnostics**: `/etc/pineapple/diagnostics.sh` is shipped again and the
  handler falls back to an inline collector if the script is missing; the
  `completed` flag is now backed by `/tmp/mk7diag.done`. A mock run produced
  ~24 KB of output and reported `completed: true`.

The emulator console at `http://<host>:8088/pineapple/` proxies the device
API. It previously only forwarded GET/POST, so PUT/DELETE calls from the UI
(theme, notification display/read/delete) failed with 501. The MK7Emu console
now forwards PUT/DELETE/PATCH as well; the flows above were repeated through
that URL against the live emulator. Direct device access on port 1471 was not
affected.

Screenshots: [dark dashboard](screens/mk7oss-dark-desktop.png),
[dark mobile](screens/mk7oss-dark-mobile.png),
[dark settings](screens/mk7oss-dark-settings.png),
[login](screens/mk7oss-login-dark.png),
[setup](screens/mk7oss-setup-dark.png).

## 11. UI polish (layout, tasks, recon)

Second pass over the phone layout and live task feedback:

* **Campaign FAB**: on phones the floating add button now sits 14 px above
  the bottom navigation instead of underneath it.
* **Subtabs**: `PageTabs` now uses React Router's location instead of
  `window.location.pathname` (which is always `/` under HashRouter), so
  exactly one top tab is highlighted. The tab strip scrolls the active tab
  into view after navigation instead of jumping back to `scrollLeft=0`.
* **Running tasks**: the notification sheet has a "Running tasks" section fed
  by `/api/recon/status`, `/api/pineap/handshakes/check` and the new
  `generating` flag on `/api/pineap/enterprise/cert`. It shows scan ID, band,
  continuous/duration, percentage, handshake capture and certificate
  generation. A pulsing dot on the bell indicates activity even with no
  unread notifications.
* **Enterprise certificate**: generation now uses `px5g-wolfssl` (small, no
  OpenSSL CLI dependency) and leaves a `/tmp/mk7cert.pending` marker for five
  seconds so the task is visible. A live run generated a valid certificate
  and changed the task from `generating: true` to `installed: true`.
* **Continuous recon**: the UI sends an explicit `continuous` flag and the
  backend prefers `scan_time` over stale `scanDuration`; a live continuous
  scan was still running after 45 s and reported `scanDuration: 0`. The mock
  scanner also had a `fd == 0` check that made mock scans exit immediately
  (`-1` is truthy); fixed to `fd < 0`.
* **Band filtering**: 2.4 GHz-only and 5 GHz-only scans now discard frames
  whose radiotap channel is in the other band. This prevents 5 GHz BSSes from
  appearing in a 2.4 GHz scan when the monitor VIF cannot leave its current
  band (the emulator's hwsim monitor currently starts on a 5 GHz radio).
* **Dialogs**: desktop dialogs have a fixed header, scrollable body, bordered
  action bar and aligned close button. On phones they become bottom sheets
  with rounded top corners, safe-area padding and a slide-up animation.
  AP/client actions (SSID pool, filters, handshake capture, deauth) are real
  outlined buttons with icons instead of flat text links; dialog footer
  actions are outlined buttons as well.
* **Toggle spacing**: adjacent Enabled/Hidden (and similar) switches are
  wrapped in a flex row with a 28 px gap; they no longer overlap on phones.

Screenshots: [running tasks](screens/mk7oss-tasks-live.png),
[campaign FAB on phone](screens/mk7oss-campaigns-mobile.png),
[AP action buttons on phone](screens/mk7oss-ap-actions-mobile.png),
[toggle spacing on phone](screens/mk7oss-toggles-mobile.png).

## 12. Sidebar, network scan feedback and bottom console

* **Sidebar scrollbar**: `.nav-list` no longer creates a horizontal scrollbar
  when the sidebar is collapsed. At desktop width `scrollWidth == clientWidth`.
* **Client-mode scan feedback**: pressing Scan disables the button, changes it
  to “Scanning…”, shows a spinner with “Scanning for nearby networks…”, and
  shows “No networks found.” if the result is empty.
* **Bottom shells**: the modal console was replaced by a docked `ShellPanel`
  backed by real PTYs (`GET /ws/terminal` WebSocket, one shell per tab):
  - opens at the bottom of the screen (above the phone navigation bar)
  - tabs are independent root shells; the plus button opens a new shell and
    each tab has its own close control
  - minimize collapses it to a slim bar; sessions stay alive
  - drag the handle at the top edge to resize the panel
  - desktop keyboard goes straight to xterm.js; the phone key bar provides
    Ctrl (sticky), Esc, Tab, arrows, ^C, ^D and Enter
  - binary WebSocket frames carry keystrokes/output; text frames carry
    terminal resize control messages

Screenshot: [root shells on phone](screens/mk7oss-terminal-mobile.png).


## 13. OTA updates and client uplink

* **Client-mode scan**: `iw dev wlan2 scan` returns `Resource busy (-16)`
  on the emulator (and exits immediately on hardware while scanning is held
  by wpa_supplicant), so the old handler returned 0 networks in ~100 ms.
  The scan handler now ensures the client STA section exists and is enabled,
  brings `wlan2` up, tries `iw scan`, then falls back to `iw scan dump`
  (polling briefly for the supplicant's first scan cache). It also:
  - keeps `wlan2` enabled on Disconnect using an idle SSID instead of an
    empty SSID (an empty STA SSID wildcard-connected to open APs) and never
    removes the interface needed for scanning
  - filters discovered BSSes to the bands the client radio actually supports
    (from `iw phy` for `wlan2`, with UCI radio fallback), so a 2.4 GHz-only
    or 5 GHz-only client radio cannot offer unconnectable APs
  - parses RSN authentication suites (PSK, SAE/WPA3, OWE, 802.1X) and
    deduplicates BSSIDs
* **Client connect**: after fixing the association race, the old
  `ifup wcli` call was found to tear down the freshly associated `wlan2`
  link a few seconds later (`reason=3 locally_generated`) and stop DHCP.
  The handler now lets netifd start `wcli` automatically when the link
  comes up, reloads only the client radio (`wifi reload <radio>`), waits for
  the generated `wpa_supplicant` config, and detects `CTRL-EVENT-CONNECTED`
  from the log rather than trusting an in-progress association. It retries a
  failed attempt once and reports real failure reasons (wrong password,
  network not found, 4-way handshake timeout, radio failure).
* **Internet uplink**: `wcli` uses `option device wlan2`, is added to the
  WAN firewall zone with masq/mtu_fix when `allow_egress` is enabled (default),
  and `allow_egress` is separate from the management `allow_wan` flag.
  `apply-egress.sh` runs from `mk7oss-defaults` (now S18, before firewall).
  If DHCP has not supplied an address yet, connect returns a warning instead
  of a false success, and the UI shows Connecting spinner/button state.
* **Emulator verification (Alpha 4 fixes)**:
  - scan from a disabled/absent client interface re-enables `wlan2` and
    returns both emulated APs
  - connect to WPA2 `Pineapple_0000`: ~12 s, IP `172.16.42.110/24`, still
    connected after 3 s
  - disconnect → immediate scan → connect: ~12 s with DHCP and stable link
  - wrong password: fails in ~26 s with “wrong password or incompatible
    Wi-Fi security”; correct password recovers in ~8 s with DHCP
  - open `Pineapple_Open`: ~6.5 s with DHCP
  - repeated connect to the same AP/config returns immediately (~0.4 s)
* **OTA**: `/api/settings/update/refresh` queries the public releases-only
  repository, chooses Stable (non-prerelease) or Alpha (prerelease), extracts
  `SHA256:` from the release body, and caches the selection in
  `/tmp/mk7_update.json`. `POST /api/settings/update/download` downloads to
  `/tmp/webupgrade.bin`, checks asset size and SHA256, and the existing apply
  endpoint runs `sysupgrade -n`. The UI has Stable/Alpha selection, Check for
  Updates, release notes, checksum and Download & Install.
* Local OTA test: a release feed with a verified 6.8 MB image was served on
  the host; refresh found it, download verified SHA256, apply rebooted the
  emulator onto the same image, and the overlay/setup state survived.
