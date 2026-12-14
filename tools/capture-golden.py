#!/usr/bin/env python3
"""Capture the MK7 HTTP API surface from a running device (or emulator).

Stores one JSON file per endpoint under test/golden/<label>/ with the request
and the raw response, so the reimplementation can be diffed against stock.
"""
import argparse, json, os, re, sys, urllib.request, urllib.error, http.cookiejar, time, hashlib

GET_PATHS = [
 "/api/status","/api/device","/api/setupRequired","/api/setupVerified","/api/setupLocal",
 "/api/checkUpdating","/api/dashboard/cards","/api/dashboard/news",
 "/api/helpers/checkonline","/api/helpers/lookupOUI/000000",
 "/api/logging/pineap","/api/logging/pineap/location","/api/logging/system",
 "/api/modules","/api/modules/available","/api/modules/packages/available",
 "/api/modules/packages/installed","/api/notifications",
 "/api/pineap/clients","/api/pineap/clients/count","/api/pineap/summary",
 "/api/pineap/settings","/api/pineap/ssids","/api/pineap/previousclients",
 "/api/pineap/handshakes","/api/pineap/handshakes/check",
 "/api/pineap/filters/client/list","/api/pineap/filters/client/mode",
 "/api/pineap/filters/ssid/list","/api/pineap/filters/ssid/mode",
 "/api/pineap/enterprise/settings","/api/pineap/enterprise/settings5",
 "/api/pineap/enterprise/basicdata","/api/pineap/enterprise/cert",
 "/api/pineap/enterprise/challengedata",
 "/api/recon/capabilities","/api/recon/status","/api/recon/scans","/api/recon/location",
 "/api/settings/button","/api/settings/cloudc2/config","/api/settings/cloudc2/tunneled",
 "/api/settings/developer/dinfo","/api/settings/developer/klog","/api/settings/developer/slog",
 "/api/settings/diagnostics/status","/api/settings/firmware/upgrading","/api/settings/leds",
 "/api/settings/management/firewall","/api/settings/management/hostname",
 "/api/settings/networking/ap/management","/api/settings/networking/ap/management5",
 "/api/settings/networking/ap/open","/api/settings/networking/ap/open5",
 "/api/settings/networking/ap/wpa","/api/settings/networking/ap/wpa5",
 "/api/settings/networking/clientmode/status","/api/settings/networking/egress",
 "/api/settings/networking/ethernet","/api/settings/networking/interfaces",
 "/api/settings/networking/recon/interface","/api/settings/networking/recon/interfaces",
 "/api/settings/networking/routes","/api/settings/resources","/api/settings/timezone",
 "/api/settings/update/channel","/api/settings/update/refresh","/api/settings/usb",
]

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", default="http://172.16.42.1:1471")
    ap.add_argument("--user", default="root")
    ap.add_argument("--password", default="hak5pineapple")
    ap.add_argument("--out", default="test/golden/stock")
    ap.add_argument("--label", default=None)
    ap.add_argument("--token", default=None)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    cj = http.cookiejar.CookieJar()
    op = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(cj))
    token = a.token
    if not token:
        req = urllib.request.Request(a.base+"/api/login", data=json.dumps({"username":a.user,"password":a.password}).encode(), headers={"Content-Type":"application/json"})
        try:
            r = op.open(req, timeout=15)
            body = r.read()
            token = json.loads(body)["token"]
            print("login ok", flush=True)
        except urllib.error.HTTPError as e:
            print("login failed", e.code, e.read()[:200]); return 1
        except Exception as e:
            print("login error", e); return 1
        # server sets AUTH_<ServerId> cookie via client normally; emulate it
        payload = json.loads(__import__("base64").urlsafe_b64decode(token.split(".")[0]+"==") if False else __import__("base64").b64decode(token.split(".")[0]+"=="))
        if "ServerId" in payload:
            cj.set_cookie(http.cookiejar.Cookie(0,"AUTH_"+payload["ServerId"],token,None,False,a.base.split("//")[1].split(":")[0],False,False,"/",True,False,None,True,None,None,{}))
    summary={}
    for p in GET_PATHS:
        name = p.strip("/").replace("/","_")
        rec={"path":p,"method":"GET","capturedAt":int(time.time())}
        try:
            r=op.open(urllib.request.Request(a.base+p, headers={"Cookie": "; ".join(f"{c.name}={c.value}" for c in cj)}), timeout=30)
            body=r.read()
            rec.update(status=r.status, contentType=r.headers.get("Content-Type"), body=body.decode("utf-8","replace"))
            try: rec["json"]=json.loads(body)
            except Exception: pass
        except urllib.error.HTTPError as e:
            body=e.read(); rec.update(status=e.code, contentType=e.headers.get("Content-Type"), body=body.decode("utf-8","replace"))
        except Exception as e:
            rec.update(status=0, error=str(e))
        with open(os.path.join(a.out,name+".json"),"w") as f: json.dump(rec,f,indent=1,sort_keys=True)
        summary[p]=rec.get("status")
        print(rec.get("status"), p, flush=True)
    with open(os.path.join(a.out,"_summary.json"),"w") as f: json.dump(summary,f,indent=1,sort_keys=True)
    with open(os.path.join(a.out,"_token.txt"),"w") as f: f.write(token or "")
    return 0
sys.exit(main())
