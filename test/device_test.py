#!/usr/bin/env python3
"""Live-device acceptance test for MK7OSS (run against a real MK7 or MK7Emu).

    python3 test/device_test.py --base http://172.16.42.1:1471 \
        --user root --password hak5pineapple --band 1 --scan-time 8

It checks authentication, the full read-only API surface against the golden
captures in test/golden/stock, then exercises the mutating paths (SSID pool,
filters, notifications, a recon scan) and restores them.
"""
import argparse, base64, glob, json, os, sys, time, urllib.error, urllib.request


class Client:
    def __init__(self, base):
        self.base = base.rstrip("/")
        self.token = None
        self.fail = 0
        self.checks = 0

    def call(self, method, path, body=None, raw=False, timeout=40):
        headers = {}
        data = None
        if body is not None:
            data = json.dumps(body).encode()
            headers["Content-Type"] = "application/json"
        if self.token:
            headers["Authorization"] = "Bearer " + self.token
        req = urllib.request.Request(self.base + path, data=data,
                                     headers=headers, method=method)
        try:
            r = urllib.request.urlopen(req, timeout=timeout)
            payload, status = r.read(), r.status
        except urllib.error.HTTPError as e:
            payload, status = e.read(), e.code
        except Exception as e:
            return 0, str(e)
        if raw:
            return status, payload
        try:
            return status, json.loads(payload) if payload else None
        except Exception:
            return status, payload.decode("utf-8", "replace")

    def ok(self, cond, name, detail=""):
        self.checks += 1
        if cond:
            print(f"  ok   {name}")
        else:
            self.fail += 1
            print(f"  FAIL {name}  {detail}")


PUBLIC = {"/api/setupRequired", "/api/setupVerified", "/api/checkUpdating"}
KNOWN_ERRORS = {
    "/api/settings/networking/ap/management5": 500,
    "/api/settings/networking/ap/open5": 500,
    "/api/settings/networking/ap/wpa5": 500,
    "/api/pineap/enterprise/settings5": 500,
    "/api/settings/networking/ethernet": 404,
    "/api/dashboard/news": 500,
    "/api/modules/available": 400,
    "/api/modules/packages/available": 400,
    "/api/server/log": 404,
}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", default="http://172.16.42.1:1471")
    ap.add_argument("--user", default="root")
    ap.add_argument("--password", default="hak5pineapple")
    ap.add_argument("--band", default="1")
    ap.add_argument("--scan-time", type=int, default=8)
    ap.add_argument("--skip-scan", action="store_true")
    a = ap.parse_args()
    c = Client(a.base)

    print("auth")
    st, v = c.call("POST", "/api/login", {"username": a.user, "password": a.password})
    if st != 200:
        print("cannot log in:", st, v)
        return 2
    c.token = v["token"]
    c.ok("." in c.token, "signed token")
    st, v = c.call("GET", "/api/status")
    c.ok(st == 200 and v.get("version") == "2.1.3", "status", v)
    c.ok(v.get("versionString", "").startswith("2.1.3"), "version string", v)

    print("golden shape comparison")
    golden_dir = os.path.join(os.path.dirname(__file__), "golden", "stock")
    for path in sorted(glob.glob(os.path.join(golden_dir, "*.json"))):
        if os.path.basename(path).startswith("_"):
            continue
        g = json.load(open(path))
        ep = g["path"]
        if g["status"] >= 400 or g["status"] == 0:
            continue
        # skip endpoints whose value legitimately depends on hardware state
        if ep in ("/api/pineap/ssids", "/api/pineap/clients",
                  "/api/pineap/previousclients", "/api/pineap/handshakes",
                  "/api/modules", "/api/recon/scans", "/api/notifications"):
            continue
        st, v = c.call("GET", ep)
        c.ok(st == 200, "status " + ep, st)
        if st != 200:
            continue
        gj = g.get("json")
        if isinstance(gj, dict) and isinstance(v, dict):
            missing = [k for k in gj if k not in v]
            c.ok(not missing, "keys " + ep, missing)
        elif isinstance(gj, list) and isinstance(v, list):
            if gj and v:
                missing = [k for k in gj[0] if k not in v[0]]
                c.ok(not missing, "row keys " + ep, missing)
            else:
                c.ok(True, "row list " + ep)

    print("read-only surface")
    for ep in ["/api/device", "/api/dashboard/cards", "/api/pineap/settings",
               "/api/pineap/summary", "/api/pineap/filters/client/mode",
               "/api/pineap/filters/ssid/mode", "/api/recon/status",
               "/api/recon/capabilities", "/api/recon/scans",
               "/api/settings/leds", "/api/settings/resources",
               "/api/settings/usb", "/api/settings/management/hostname",
               "/api/settings/management/firewall", "/api/settings/timezone",
               "/api/settings/networking/interfaces",
               "/api/settings/networking/routes",
               "/api/settings/networking/egress",
               "/api/settings/networking/recon/interfaces",
               "/api/settings/networking/clientmode/status",
               "/api/checkUpdating", "/api/helpers/checkonline",
               "/api/settings/developer/dinfo"]:
        st, v = c.call("GET", ep)
        c.ok(st == 200, ep, st)

    print("SSID pool")
    st, before = c.call("GET", "/api/pineap/ssids")
    b64 = base64.b64encode(b"mk7oss-acceptance").decode()
    st, v = c.call("PUT", "/api/pineap/ssids/ssid", {"ssid": b64})
    c.ok(st == 200 and v.get("success") is True, "add SSID", v)
    st, v = c.call("GET", "/api/pineap/ssids")
    c.ok("mk7oss-acceptance" in (v.get("ssids") or ""), "SSID visible", v)
    st, v = c.call("DELETE", "/api/pineap/ssids/ssid", {"ssid": b64})
    c.ok(st == 200, "delete SSID", v)

    print("filters")
    st, v = c.call("PUT", "/api/pineap/filters/client/list", {"mac": "02:00:00:00:de:ad"})
    st, v = c.call("GET", "/api/pineap/filters/client/list")
    c.ok("02:00:00:00:de:ad" in (v or ""), "client filter add", v)
    c.call("DELETE", "/api/pineap/filters/client/list", {"mac": "02:00:00:00:de:ad"})
    st, v = c.call("GET", "/api/pineap/filters/client/list")
    c.ok("02:00:00:00:de:ad" not in (v or ""), "client filter remove", v)

    print("notifications")
    st, v = c.call("GET", "/api/notifications")
    c.ok(isinstance(v, list), "notifications list", v)
    st, v = c.call("PUT", "/api/notifications/read")
    c.ok(st == 200, "mark notifications read", v)

    print("handshakes")
    st, v = c.call("GET", "/api/pineap/handshakes")
    c.ok(st == 200 and "handshakes" in v, "handshake list", v)
    st, v = c.call("GET", "/api/pineap/handshakes/check")
    c.ok(st == 200 and "captureRunning" in v, "handshake status", v)

    if not a.skip_scan:
        print("recon scan")
        st, v = c.call("POST", "/api/recon/start", {
            "live": False, "autoHandshake": False,
            "scan_time": a.scan_time, "band": a.band})
        c.ok(st == 200 and v.get("scanRunning") is True, "scan start", v)
        sid = v.get("scanID")
        deadline = time.time() + a.scan_time + 15
        while time.time() < deadline:
            time.sleep(2)
            st, s = c.call("GET", "/api/recon/status")
            if not s.get("scanRunning"):
                break
        c.ok(st == 200 and s.get("scanRunning") is False, "scan finished", s)
        st, v = c.call("GET", "/api/recon/scans")
        c.ok(isinstance(v, list) and any(x["scan_id"] == sid for x in v),
             "scan listed", v)
        st, v = c.call("GET", f"/api/recon/scans/{sid}/summary")
        for key in ("channels", "encryption", "numAps", "numClients"):
            c.ok(key in v, "summary " + key)
        st, v = c.call("POST", f"/api/recon/scans/{sid}/ap",
                       {"search": "", "page": 0, "pageSize": 20,
                        "sortCol": "signal", "sortDir": "desc"})
        c.ok(st == 200 and "aps" in v and "totalLength" in v, "AP page", v)
        if v.get("aps"):
            ap = v["aps"][0]
            print("       found", v["totalLength"], "APs; first:", ap.get("ssid"),
                  ap.get("bssid"), "ch", ap.get("channel"), "enc", ap.get("encryption"))
        st, v = c.call("POST", f"/api/recon/scans/{sid}/client",
                       {"search": "", "page": 0, "pageSize": 20,
                        "sortCol": "last_seen", "sortDir": "desc"})
        c.ok(st == 200 and "clients" in v, "client page", v)
        if v.get("clients"):
            print("       clients:", v["totalLength"])

    print("web UI")
    st, body = c.call("GET", "/", raw=True)
    c.ok(st == 200 and b"<title>WiFi Pineapple" in body, "UI index", st)
    st, body = c.call("GET", "/mk7oss/", raw=True)
    c.ok(st == 200 and b"<title>WiFi Pineapple MK7</title>" in body, "mk7oss UI", st)
    st, body = c.call("GET", "/mk7oss/app.js", raw=True)
    c.ok(st == 200 and b"renderRecon" in body, "mk7oss bundle", st)

    print(f"\n{c.checks - c.fail}/{c.checks} checks passed")
    return 1 if c.fail else 0


if __name__ == "__main__":
    sys.exit(main())
