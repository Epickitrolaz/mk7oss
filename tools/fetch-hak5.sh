#!/bin/bash
# Download every firmware / recovery image / tool Hak5 publishes for the MK7.
#
# Usage: tools/fetch-hak5.sh [DEST]
# Default destination: /var/mnt/data/hak5/wifipineapplemk7
#
# The Hak5 download portal is a public API:
#   GET /api/devices/wifipineapplemk7            -> manifest (tools + firmwares)
#   GET /api/devices/wifipineapplemk7/firmwares  -> versions + SHA-256
#   GET /api/devices/wifipineapplemk7/firmwares/<version>   (302 to GCS)
#   GET /api/devices/wifipineapplemk7/recovery
#   GET /api/devices/wifipineapplemk7/tools/wp7.sh/1.0/linux
#
# Images are not redistributed with MK7OSS; they are downloaded directly from
# Hak5 under Hak5's terms.
set -euo pipefail
DEST=${1:-/var/mnt/data/hak5/wifipineapplemk7}
mkdir -p "$DEST"/{firmwares,recovery,tools}

python3 - "$DEST" <<'PY'
import concurrent.futures as cf
import hashlib, json, os, subprocess, sys, urllib.request

dest = sys.argv[1]
BASE = "https://downloads.hak5.org/api/devices/wifipineapplemk7"

def get_json(url):
    with urllib.request.urlopen(url, timeout=60) as r:
        return json.load(r)

device = get_json(BASE)
versions = get_json(BASE + "/firmwares")
recovery = get_json(BASE + "/recovery")

def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()

def download(job):
    sub, name, url, digest, meta = job
    path = os.path.join(dest, sub, name)
    if os.path.exists(path) and digest and sha256(path) == digest:
        print("have", sub, name, flush=True)
        meta.update(file=path, sha256_ok=True)
        return meta
    print("get ", sub, name, flush=True)
    tmp = path + ".part"
    subprocess.run(["curl", "-fsSL", "--retry", "3", "-o", tmp, url], check=True)
    got = sha256(tmp)
    ok = (not digest) or got == digest
    meta.update(file=path, sha256=got, sha256_ok=ok)
    if ok:
        os.replace(tmp, path)
    else:
        os.replace(tmp, path + ".bad")
        print("SHA256 MISMATCH", name, got, digest, flush=True)
    return meta

jobs, seen = [], set()
for fw in versions:
    if fw["version"] in seen:
        continue
    seen.add(fw["version"])
    jobs.append(("firmwares", fw["version"] + ".bin",
                 BASE + "/firmwares/" + fw["version"],
                 fw.get("checksum", ""), fw))
for rec in recovery:
    jobs.append(("recovery", "mk7_recovery_1.0.1.bin",
                 "https://storage.googleapis.com/hak5-dl.appspot.com/"
                 "wifipineapplemk7/firmwares/recovery/mk7_recovery_1.0.1.bin",
                 rec.get("checksum", ""), rec))

with cf.ThreadPoolExecutor(4) as ex:
    done = list(ex.map(download, jobs))

tools = []
for t in device.get("tools", []):
    name = t["name"]
    url = f"{BASE}/tools/{name}/{t.get('version', '1.0')}/linux"
    path = os.path.join(dest, "tools", name)
    print("tool", name, flush=True)
    subprocess.run(["curl", "-fsSL", "--retry", "3", "-o", path, url], check=True)
    t["file"] = path
    t["sha256"] = sha256(path)
    t["sha256_ok"] = (not t.get("checksum")) or t["sha256"] == t["checksum"]
    tools.append(t)

repos = ["pineapple-modules", "pineapple-community-packages", "mk7-docs", "libwifi"]
os.makedirs(os.path.join(dest, "software"), exist_ok=True)
repo_info = []
for repo in repos:
    try:
        meta = get_json("https://api.github.com/repos/hak5/" + repo)
        branch = meta.get("default_branch", "master")
        url = f"https://codeload.github.com/hak5/{repo}/zip/refs/heads/{branch}"
        zpath = os.path.join(dest, "software", repo + ".zip")
        print("repo", repo, branch, flush=True)
        subprocess.run(["curl", "-fsSL", "--retry", "3", "-o", zpath, url], check=True)
        subprocess.run(["unzip", "-q", "-o", zpath, "-d", os.path.join(dest, "software", repo)],
                       check=True)
        repo_info.append({"repo": repo, "branch": branch, "file": zpath,
                          "sha256": sha256(zpath)})
    except Exception as e:
        print("repo failed", repo, e, flush=True)

index = {
    "source": BASE,
    "software": repo_info,
    "firmwares": [d for d in done if d["file"].find("/firmwares/") >= 0],
    "recovery": [d for d in done if d["file"].find("/recovery/") >= 0],
    "tools": tools,
}
with open(os.path.join(dest, "index.json"), "w") as f:
    json.dump(index, f, indent=2)

bad = [d for d in index["firmwares"] if not d.get("sha256_ok")]
print(f"done: {len(index['firmwares'])} firmware images, "
      f"{len(index['recovery'])} recovery, {len(tools)} tools, "
      f"{len(bad)} checksum failures")
sys.exit(1 if bad else 0)
PY
