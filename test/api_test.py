#!/usr/bin/env python3
"""Integration tests for mk7d (host --mock mode).

Exercises the same HTTP surface the stock UI uses and asserts response shapes
observed on the real firmware (see test/golden/stock).
"""
import argparse, base64, json, sys, time, urllib.request, urllib.error

class Client:
    def __init__(self, base):
        self.base = base.rstrip("/")
        self.token = None
        self.fail = 0

    def call(self, method, path, body=None, raw=False, headers=None):
        data = None
        h = dict(headers or {})
        if body is not None:
            if isinstance(body, (dict, list)):
                data = json.dumps(body).encode()
                h["Content-Type"] = "application/json"
            elif isinstance(body, bytes):
                data = body
            else:
                data = str(body).encode()
        if self.token:
            h["Authorization"] = "Bearer " + self.token
        req = urllib.request.Request(self.base + path, data=data, headers=h, method=method)
        try:
            r = urllib.request.urlopen(req, timeout=20)
            payload = r.read()
            status = r.status
        except urllib.error.HTTPError as e:
            payload = e.read()
            status = e.code
        if raw:
            return status, payload
        try:
            return status, json.loads(payload) if payload else None
        except Exception:
            return status, payload.decode("utf-8", "replace")

    def ok(self, cond, name, detail=""):
        if cond:
            print(f"  ok   {name}")
        else:
            self.fail += 1
            print(f"  FAIL {name} {detail}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", default="http://127.0.0.1:15500")
    ap.add_argument("--root", default="/tmp/mk7oss-test/root")
    a = ap.parse_args()
    c = Client(a.base)

    print("auth")
    st, v = c.call("POST", "/api/login", {"username": "root", "password": "wrong"})
    c.ok(st == 401, "bad password rejected", st)
    st, v = c.call("POST", "/api/login", {"username": "root", "password": "hak5pineapple"})
    c.ok(st == 200 and isinstance(v.get("token"), str) and v["token"].count(".") == 1,
         "login returns signed token", v)
    c.token = v["token"]
    st, v = c.call("GET", "/api/status")
    c.ok(st == 200 and v.get("version") == "2.1.3", "status", v)
    c.ok("warnings" in v and "usb_radio" in v["warnings"], "status warnings shape")
    st, v = c.call("GET", "/api/device")
    c.ok(v == {"device": "standard"}, "device", v)

    print("setup state")
    st, v = c.call("GET", "/api/setupRequired")
    c.ok(v.get("required") is True, "setup required flag", v)
    st, v = c.call("GET", "/api/setupVerified")
    c.ok(v.get("verified") == 0, "setup verified 0 while required", v)
    st, v = c.call("POST", "/api/setup", {
        "password": "hak5pineapple", "confirm_password": "hak5pineapple",
        "timezone": "UTC", "management_ssid": "Pineapple_0000",
        "open_ssid": "Pineapple_Open", "management_password": "pineapplesareyummy",
        "current_country": "US", "hideOpenAP": False, "disableOpenAP": False,
        "hideManagementAP": False, "disableManagementAP": False,
        "client_filter_mode": "deny", "ssid_filter_mode": "deny",
        "client_filter": "", "ssid_filter": ""})
    c.ok(st == 200 and v.get("success") is True, "setup succeeds", v)
    st, v = c.call("GET", "/api/setupRequired")
    c.ok(v.get("required") is False, "setup flag cleared", v)
    st, v = c.call("GET", "/api/setupVerified")
    c.ok(v.get("verified") == 1 and "changelog" in v, "setup verified", v)
    st, v = c.call("GET", "/api/setupLocal")
    c.ok(st == 500 and "setup_required" in v.get("error", ""), "setupLocal mirrors stock error", v)

    print("settings")
    st, v = c.call("GET", "/api/settings/leds")
    c.ok(st == 200 and len(v["LEDs"]) == 3, "leds", v)
    c.ok("eth0" in v["Interfaces"] and "wlan1mon" in v["Interfaces"], "led interfaces map")
    st, v = c.call("PUT", "/api/settings/leds", {"id": "red", "trigger": "heartbeat"})
    c.ok(st == 200 and v.get("success") is True, "led update", v)
    st, v = c.call("GET", "/api/settings/leds")
    c.ok([x for x in v["LEDs"] if x["id"] == "red"][0]["trigger"] == "heartbeat", "led persisted")
    st, v = c.call("GET", "/api/settings/button")
    c.ok("button_script" in v, "button script")
    st, v = c.call("PUT", "/api/settings/timezone", {"timezone": "Europe/Berlin"})
    c.ok(v.get("success") is True, "timezone set", v)
    st, v = c.call("GET", "/api/settings/timezone")
    c.ok(v.get("timezone") == "Europe/Berlin", "timezone read")
    st, v = c.call("GET", "/api/settings/ui/theme")
    c.ok(st == 200 and v.get("theme") in ("light", "dark"), "theme read", v)
    st, v = c.call("PUT", "/api/settings/ui/theme", {"theme": "dark"})
    c.ok(st == 200 and v.get("success") is True, "theme set", v)
    st, v = c.call("GET", "/api/settings/ui/theme")
    c.ok(v.get("theme") == "dark", "theme persisted", v)
    st, v = c.call("PUT", "/api/settings/ui/theme", {"theme": "light"})
    c.ok(st == 200, "theme reset", v)
    st, v = c.call("PUT", "/api/settings/management/hostname", {"hostname": "pineapple-lab"})
    c.ok(v.get("success") is True, "hostname set", v)
    st, v = c.call("GET", "/api/settings/management/hostname")
    c.ok(v.get("hostname") == "pineapple-lab", "hostname read", v)
    st, v = c.call("GET", "/api/logging/tail?source=system")
    c.ok(st == 200 and isinstance(v.get("lines"), list) and "offset" in v, "log tail", v)
    st, v = c.call("GET", "/api/settings/resources")
    c.ok(st == 200 and isinstance(v, list) and v and "usep" in v[0], "resources", v)
    st, v = c.call("GET", "/api/settings/networking/interfaces")
    c.ok(st == 200 and isinstance(v, list) and v and "addrs" in v[0], "interfaces", v)
    st, v = c.call("GET", "/api/settings/networking/routes")
    c.ok(st == 200 and "routes" in v, "routes", v)
    st, v = c.call("GET", "/api/settings/networking/egress")
    c.ok(st == 200 and "enabled" in v, "egress", v)
    st, v = c.call("GET", "/api/settings/networking/ethernet")
    c.ok(st in (200, 404), "ethernet shape", st)
    st, v = c.call("GET", "/api/settings/networking/recon/interfaces")
    c.ok(v["interfaces"][0]["interface"] == "wlan1mon", "recon interfaces", v)

    print("access points")
    st, v = c.call("GET", "/api/settings/networking/ap/open")
    c.ok(v.get("ssid") == "Pineapple_Open" and "channel" in v, "open ap", v)
    st, v = c.call("PUT", "/api/settings/networking/ap/open", {"ssid": "Lab_Open", "hidden": False, "enabled": True})
    c.ok(v.get("success") is True, "open ap update", v)
    st, v = c.call("GET", "/api/settings/networking/ap/open")
    c.ok(v.get("ssid") == "Lab_Open", "open ap persisted", v)
    st, v = c.call("GET", "/api/settings/networking/ap/management")
    c.ok(v.get("ssid") == "Pineapple_0000", "management ap", v)
    st, v = c.call("GET", "/api/settings/networking/ap/wpa")
    c.ok(v.get("auth") == "psk2+ccmp", "wpa ap", v)
    st, v = c.call("GET", "/api/settings/networking/ap/open5")
    c.ok(st == 500 and v.get("error") == "Not valid on this platform", "5GHz rejected on standard", v)

    print("pineap")
    st, v = c.call("GET", "/api/pineap/settings")
    s = v.get("settings", {})
    c.ok(v.get("mode") == "advanced" and s.get("autostart") is True, "pineap settings", v)
    for key in ("ap_channel", "karma", "beacon_responses", "capture_ssids",
                "broadcast_ssid_pool", "pineap_interface", "handshakes_path"):
        c.ok(key in s, "pineap key " + key)
    st, v = c.call("PUT", "/api/pineap/settings", {"mode": "advanced", "settings": {"karma": True}})
    c.ok(v.get("success") is True, "pineap settings update", v)
    st, v = c.call("GET", "/api/pineap/summary")
    c.ok(v.get("karmaNetwork") == "on" and "ssidFilterLen" in v, "summary reflects karma", v)
    st, v = c.call("GET", "/api/pineap/enterprise/cert")
    c.ok(st == 200 and "installed" in v and "generating" in v, "enterprise cert status", v)

    st, v = c.call("GET", "/api/pineap/ssids")
    c.ok(isinstance(v.get("ssids"), str), "ssid pool is a string", v)
    c.call("DELETE", "/api/pineap/ssids")
    b64 = base64.b64encode(b"Test_Network").decode()
    st, v = c.call("PUT", "/api/pineap/ssids/ssid", {"ssid": b64})
    c.ok(v.get("success") is True, "ssid add (base64)", v)
    st, v = c.call("PUT", "/api/pineap/ssids/ssid", {"ssid": "Plain_Network"})
    c.ok(v.get("success") is True, "ssid add (plain)", v)
    st, v = c.call("GET", "/api/pineap/ssids")
    c.ok(set(v["ssids"].split("\n")) == {"Test_Network", "Plain_Network"}, "ssid pool list", v)
    st, v = c.call("DELETE", "/api/pineap/ssids/ssid", {"ssid": b64})
    st, v = c.call("GET", "/api/pineap/ssids")
    c.ok(v["ssids"] == "Plain_Network", "ssid delete", v)
    st, v = c.call("DELETE", "/api/pineap/ssids")
    c.ok(v.get("success") is True, "ssid clear", v)

    st, v = c.call("GET", "/api/pineap/filters/client/mode")
    c.ok(v.get("mode") in ("deny", "allow"), "client filter mode", v)
    st, v = c.call("PUT", "/api/pineap/filters/client/mode", {"mode": "allow"})
    st, v = c.call("GET", "/api/pineap/filters/client/mode")
    c.ok(v.get("mode") == "allow", "client filter mode saved", v)
    c.call("PUT", "/api/pineap/filters/client/list", {"mac": "aa:bb:cc:dd:ee:ff"})
    c.call("PUT", "/api/pineap/filters/ssid/list", {"ssid": "secret"})
    st, v = c.call("GET", "/api/pineap/filters/client/list")
    c.ok(v == "aa:bb:cc:dd:ee:ff", "client filter list", v)
    st, v = c.call("GET", "/api/pineap/filters/ssid/list")
    c.ok(v == "secret", "ssid filter list", v)
    c.call("DELETE", "/api/pineap/filters/client/list", {"mac": ""})
    c.call("DELETE", "/api/pineap/filters/ssid/list", {"ssid": ""})
    st, v = c.call("GET", "/api/pineap/filters/ssid/list")
    c.ok(v == "", "ssid filter cleared", v)

    st, v = c.call("GET", "/api/pineap/clients")
    c.ok(v is None, "clients null when empty", v)
    st, v = c.call("GET", "/api/pineap/clients/count")
    c.ok(v == "0", "clients count string", v)
    st, v = c.call("GET", "/api/pineap/previousclients")
    c.ok(v is None, "previous clients null", v)
    st, v = c.call("GET", "/api/pineap/handshakes")
    c.ok(v == {"handshakes": None}, "handshakes empty", v)
    st, v = c.call("GET", "/api/pineap/handshakes/check")
    c.ok(v == {"captureRunning": False, "bssid": ""}, "handshake check", v)

    print("notifications")
    st, v = c.call("GET", "/api/notifications")
    c.ok(isinstance(v, list), "notifications list", v)
    st, v = c.call("PUT", "/api/notifications/read", None)
    c.ok(v.get("success") is True, "notifications mark read", v)

    print("recon")
    st, v = c.call("GET", "/api/recon/status")
    c.ok(v.get("scanRunning") is False and "scanPercent" in v, "recon idle", v)
    st, v = c.call("GET", "/api/recon/capabilities")
    c.ok(v.get("fiveGhz") is True, "recon capabilities", v)
    st, v = c.call("POST", "/api/recon/start",
                   {"live": False, "autoHandshake": False, "scan_time": 0,
                    "continuous": True, "band": "0"})
    c.ok(st == 200 and v.get("continuous") is True and v.get("scanDuration") == 0,
         "continuous recon start", v)
    c.call("POST", "/api/recon/stop", {})
    time.sleep(0.4)
    st, v = c.call("POST", "/api/recon/start",
                   {"live": False, "autoHandshake": False, "scan_time": 1, "band": "0"})
    c.ok(st == 200 and v.get("scanRunning") is True and "scanID" in v, "recon start", v)
    time.sleep(2.5)
    st, v = c.call("GET", "/api/recon/scans")
    c.ok(st == 200 and isinstance(v, list) and v and "scan_id" in v[0] and "date" in v[0],
         "scan list shape", v)
    sid = v[0]["scan_id"]
    st, v = c.call("GET", f"/api/recon/scans/{sid}/summary")
    for key in ("channels", "encryption", "numAps", "numClients",
                "numAssociatedClients", "numUnassociatedClients", "numOutOfRangeClients"):
        c.ok(key in v, "summary key " + key)
    st, v = c.call("POST", f"/api/recon/scans/{sid}/ap",
                   {"search": "", "page": 0, "pageSize": 10, "sortCol": "ssid", "sortDir": "asc"})
    c.ok(v.get("totalLength") == 0 and v.get("page") == 0 and isinstance(v.get("aps"), list),
         "ap page shape", v)
    st, v = c.call("POST", f"/api/recon/scans/{sid}/client",
                   {"search": "", "page": 0, "pageSize": 10, "sortCol": "mac", "sortDir": "asc"})
    c.ok("totalLength" in v and isinstance(v.get("clients"), list), "client page shape", v)
    st, v = c.call("DELETE", f"/api/recon/scans/{sid}")
    c.ok(v.get("success") is True, "scan delete", v)

    print("misc")
    st, v = c.call("GET", "/api/checkUpdating")
    c.ok(v == {"updating": False, "version": ""}, "checkUpdating", v)
    st, v = c.call("GET", "/api/dashboard/cards")
    c.ok("systemStatus" in v and "cpuUsage" in v["systemStatus"], "dashboard cards", v)
    st, v = c.call("GET", "/api/helpers/lookupOUI/000000")
    c.ok(v.get("vendor") == "XEROX CORPORATION", "OUI lookup", v)
    st, v = c.call("PUT", "/api/campaigns/create", {"name": "testcamp", "ssid": "x"})
    c.ok(v.get("success") is True, "campaign create", v)
    st, v = c.call("GET", "/api/campaigns")
    c.ok(any(x["name"] == "testcamp" for x in (v.get("campaigns") or [])), "campaign list", v)
    c.call("PUT", "/api/campaigns/testcamp/enable", None)
    st, v = c.call("GET", "/api/campaigns")
    c.ok([x for x in (v.get("campaigns") or []) if x["name"] == "testcamp"][0]["enabled"] is True, "campaign enabled")
    c.call("DELETE", "/api/campaigns/testcamp/disable", None)
    c.call("DELETE", "/api/campaigns/testcamp", None)
    st, v = c.call("GET", "/api/campaigns")
    c.ok(not any(x["name"] == "testcamp" for x in (v.get("campaigns") or [])), "campaign delete")
    st, v = c.call("POST", "/api/reboot", None)
    c.ok(v.get("success") is True, "reboot accepted", v)
    st, v = c.call("GET", "/")
    c.ok(st == 200 and 'id="root"' in v, "UI index served", st)
    st, v = c.call("GET", "/logo.png", raw=True)
    c.ok(st == 200 and len(v) > 1000, "UI logo served", st)

    print()
    if c.fail:
        print(f"FAILED: {c.fail} checks")
        return 1
    print("all checks passed")
    return 0

sys.exit(main())
