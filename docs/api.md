# HTTP API

Base URL `http://172.16.42.1:1471`. All routes except the public ones require
a session token (cookie `AUTH_<ServerId>` or `Authorization: Bearer <token>`).
Empty collections are returned as JSON `null` where the stock server does so.

## Public

| Method | Path | Notes |
| --- | --- | --- |
| POST | `/api/login` | `{username,password}` → `{token}`; 401 on failure |
| POST | `/api/logout` | clears the client session |
| GET | `/api/setupRequired` | `{required,usb_enroll,flash_error}` |
| GET | `/api/setupVerified` | `{verified,changelog}` |
| GET | `/api/setupLocal` | 500 when setup is already complete (stock behaviour) |
| POST | `/api/setup` | full first-boot configuration |
| GET | `/api/checkUpdating` | `{updating,version}` |

## System

| Method | Path | Notes |
| --- | --- | --- |
| GET | `/api/status` | version, uptime, hostname, warnings, adapter |
| GET | `/api/device` | `{"device":"standard"}` |
| POST | `/api/reboot`, `/api/shutdown` | accepted, then delayed action |
| GET | `/api/dashboard/cards` | CPU/memory/disk/clients/SSIDs |
| GET | `/api/dashboard/news` | 500 when offline |
| GET | `/api/dashboard/openWs` | WebSocket status frames |
| GET | `/api/helpers/checkonline` | `{online}` |
| GET | `/api/helpers/lookupOUI/{mac}` | `{available,vendor}` |
| GET | `/api/logging/system`, `/api/logging/pineap` | SSE log streams |
| GET/PUT | `/api/logging/pineap/location` | recon log directory |
| GET | `/api/settings/developer/{dinfo,klog,slog}` | text / SSE |
| POST/GET | `/api/settings/diagnostics/{start,status}` | diagnostics bundle |
| PUT | `/api/settings/firmware/update` | multipart firmware upload |
| GET | `/api/settings/firmware/upgrading` | upgrade state |
| POST | `/api/settings/update/{apply,reinstall}` | run upgrade |
| GET/PUT | `/api/settings/update/{channel,refresh}` | release channel |
| POST | `/api/settings/ui/oui/download` | refresh OUI table |

## Settings

| Method | Path | Body / notes |
| --- | --- | --- |
| GET/PUT | `/api/settings/leds` | `{id,trigger}` or `{LEDs:[...]}` |
| GET/PUT | `/api/settings/button` | `{button_script}` |
| GET/PUT | `/api/settings/timezone` | `{timezone}` |
| PUT | `/api/settings/synctime` | `{timestamp}` |
| GET | `/api/settings/resources` | array of filesystems |
| GET | `/api/settings/usb` | `{devices}` |
| PUT | `/api/settings/users/password` | `{old_password,new_password,confirm_password}` |
| GET/PUT | `/api/settings/management/hostname` | `{hostname}` |
| GET/PUT | `/api/settings/management/firewall` | `{allowAll,allowOpen,allowEvil,allowWan}` |
| GET/PUT/DELETE | `/api/settings/cloudc2/config` | enrollment file |
| GET/PUT | `/api/settings/cloudc2/tunneled` | `{tunneled}` |
| GET | `/api/settings/networking/interfaces` | name, index, mtu, MAC, flags, CIDRs |
| GET | `/api/settings/networking/routes` | `{routes}` (route -n text) |
| GET/PUT | `/api/settings/networking/egress` | `{enabled}` |
| GET/PUT | `/api/settings/networking/ethernet` | `{interface,ip,dhcp,staticip,...}` |
| GET/PUT | `/api/settings/networking/recon/interface` | `{interface}` |
| GET | `/api/settings/networking/recon/interfaces` | available monitors |
| POST | `/api/settings/networking/clientmode/scan` | `{results:[...]}` |
| POST | `/api/settings/networking/clientmode/connect` | `{ssid,bssid,password,encryption,hidden,interface}` |
| POST | `/api/settings/networking/clientmode/disconnect` | — |
| GET | `/api/settings/networking/clientmode/status` | interfaces/connected/ssid/ip |
| GET/PUT | `/api/settings/networking/ap/open` | `{ssid,bssid,country,channel,hidden,enabled}` |
| GET/PUT | `/api/settings/networking/ap/management` | `{ssid,bssid,password,hidden,enabled}` |
| GET/PUT | `/api/settings/networking/ap/wpa` | `{ssid,bssid,auth,password,hidden,enabled,capture_handshakes}` |
| * | `.../open5`, `.../management5`, `.../wpa5` | 500 “Not valid on this platform” |

## PineAP

| Method | Path | Notes |
| --- | --- | --- |
| GET/PUT | `/api/pineap/settings` | `{mode,settings:{...}}` (UCI `pineap`) |
| GET | `/api/pineap/summary` | karma/open/wpa/enterprise/filter summary |
| GET/DELETE | `/api/pineap/ssids` | `{ssids:"a\nb"}` |
| PUT/DELETE | `/api/pineap/ssids/ssid` | `{ssid}` — base64 or plain |
| GET/PUT/DELETE | `/api/pineap/filters/{client,ssid}/list` | newline-separated string |
| GET/PUT | `/api/pineap/filters/{client,ssid}/mode` | `{mode:"allow"|"deny"}` |
| GET | `/api/pineap/clients` | array or `null`; `client_mac`, bssid, ssid, signal |
| GET | `/api/pineap/clients/count` | JSON **string** |
| DELETE | `/api/pineap/clients/kick` | `{mac}` |
| GET | `/api/pineap/previousclients` | array or `null` |
| DELETE | `/api/pineap/previousclients/remove` | `{mac}` |
| GET | `/api/pineap/handshakes` | `{handshakes:[...]}` with pcap/hashcat metadata |
| POST | `/api/pineap/handshakes/{start,stop}` | `{bssid,ssid,channel}` |
| GET | `/api/pineap/handshakes/check` | `{captureRunning,bssid}` |
| DELETE | `/api/pineap/handshakes/{delete,/}` | single or all |
| GET/PUT | `/api/pineap/handshakes/location` | `{location}` |
| POST | `/api/pineap/deauth/ap` | `{bssid,channel,multiplier,clients:[...]}` |
| POST | `/api/pineap/deauth/client` | `{bssid,mac,channel,multiplier}` |
| GET/PUT | `/api/pineap/enterprise/settings` | `{enabled,associations,ssid,bssid,type,downgrade}` |
| GET/DELETE | `/api/pineap/enterprise/cert` | `{installed}` |
| GET/DELETE | `/api/pineap/enterprise/{basicdata,challengedata}` | captured EAP data |
| POST | `/api/pineap/enterprise/generatecert` | generates a self-signed cert |

## Recon

| Method | Path | Notes |
| --- | --- | --- |
| POST | `/api/recon/start` | `{live,autoHandshake,scan_time,band}`; band 0/1/2 |
| POST | `/api/recon/stop` | `{success}` |
| GET | `/api/recon/status` | `{captureRunning,scanRunning,continuous,scanPercent,scanID,scanDuration,band,autoHandshake}` |
| GET | `/api/recon/scans` | array of `{scan_id,date}` or `null` |
| GET | `/api/recon/scans/{id}` | scan row |
| GET | `/api/recon/scans/{id}/summary` | `{channels,encryption,numAps,numClients,numAssociatedClients,numUnassociatedClients,numOutOfRangeClients}` |
| POST | `/api/recon/scans/{id}/ap` | `{search,page,pageSize,sortCol,sortDir}` → `{totalLength,aps,page}` |
| POST | `/api/recon/scans/{id}/client` | same → `{totalLength,clients,page}` |
| POST | `/api/recon/scans/{id}/download/json` | full scan JSON |
| DELETE | `/api/recon/scans/{id}` | delete scan and rows |
| GET | `/api/recon/capabilities` | `{fiveGhz}` |
| POST | `/api/recon/tags` | `{scan_id,bssid}` → tagged IEs |
| GET/PUT | `/api/recon/location` | recon database directory |

## Modules, notifications, campaigns

| Method | Path | Notes |
| --- | --- | --- |
| POST | `/api/module/request` | `{module,action,...}` proxied to the module socket |
| GET | `/api/modules` | array or `null` |
| GET | `/api/modules/available` | 400 when offline |
| PUT | `/api/modules/install` | online module install |
| PUT | `/api/modules/sideload/tar` | multipart tar.gz |
| POST | `/api/modules/favourite/{name}` | `{favourite}` |
| DELETE | `/api/modules/{name}` | uninstall |
| GET | `/api/modules/packages/{available,installed}` | opkg list |
| POST/DELETE | `/api/modules/packages/{install,remove}` | `{name}` |
| GET/PUT/DELETE | `/api/notifications` | list / mark all read / clear |
| PUT | `/api/notifications/{id}/displayed` | mark displayed |
| DELETE | `/api/notifications/{id}` | delete one |
| GET | `/api/campaigns` | `{campaigns:[...]}` |
| PUT | `/api/campaigns/create` | campaign config |
| PUT/DELETE | `/api/campaigns/{name}/{enable,disable}` | toggle |
| DELETE | `/api/campaigns/{name}` | delete |
| GET/DELETE | `/api/campaigns/reports` | report files |

## Error format

Errors are `{"error":"..."}` with the HTTP status the stock server uses
(400 validation, 401 auth, 404 missing, 500 platform/hardware error).
