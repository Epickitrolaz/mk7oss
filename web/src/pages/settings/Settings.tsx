import { useEffect, useRef, useState } from "react";
import { apiUrl, get, post, put, api } from "../../api";
import { useTheme } from "../../theme";
import {
  Card, Empty, Field, Icon, PageTabs, Toggle, useInterval, useSnack,
} from "../../components";

const settingsTabs = [
  { key: "general", label: "General", icon: "settings", to: "/settings" },
  { key: "networking", label: "Networking", icon: "dns", to: "/settings/networking" },
  { key: "wifi", label: "WiFi", icon: "router", to: "/settings/wifi" },
  { key: "led", label: "LED", icon: "highlight", to: "/settings/led" },
  { key: "advanced", label: "Advanced", icon: "code", to: "/settings/advanced" },
  { key: "help", label: "Help", icon: "help", to: "/settings/help" },
];

function bytes(n: string | number) {
  let v = Number(n) || 0;
  const u = ["B", "KB", "MB", "GB", "TB"];
  let i = 0;
  while (v >= 1024 && i < u.length - 1) { v /= 1024; i++; }
  return `${v.toFixed(i ? 1 : 0)} ${u[i]}`;
}

export function SettingsGeneralPage() {
  const snack = useSnack();
  const { theme, setTheme } = useTheme();
  const [tz, setTz] = useState("UTC");
  const [tzOriginal, setTzOriginal] = useState("UTC");
  const [script, setScript] = useState("");
  const [resources, setResources] = useState<any[]>([]);
  const [usb, setUsb] = useState("");
  const [pw, setPw] = useState({ old: "", next: "", confirm: "" });

  useEffect(() => {
    document.title = "WiFi Pineapple";
    get<{ timezone: string }>("/api/settings/timezone").then((r) => { setTz(r.timezone); setTzOriginal(r.timezone); }).catch(() => {});
    get<{ button_script: string }>("/api/settings/button").then((r) => setScript(r.button_script)).catch(() => {});
    get<any[]>("/api/settings/resources").then((r) => setResources(Array.isArray(r) ? r : [])).catch(() => {});
    get<{ devices: string }>("/api/settings/usb").then((r) => setUsb(r.devices || "")).catch(() => {});
  }, []);

  const saveTz = async () => {
    try { await put("/api/settings/timezone", { timezone: tz }); snack("Timezone saved"); setTzOriginal(tz); }
    catch (e: any) { snack(e.message, true); }
  };
  const syncTime = async () => {
    const d = new Date();
    const timestamp = `${d.getUTCFullYear()}-${d.getUTCMonth() + 1}-${d.getUTCDate()} ${d.getUTCHours()}:${d.getUTCMinutes()}:${d.getUTCSeconds()}`;
    try { await put("/api/settings/synctime", { timestamp }); snack("Time synced to browser"); }
    catch (e: any) { snack(e.message, true); }
  };
  const saveScript = async () => {
    try { await put("/api/settings/button", { button_script: script }); snack("Saved Script"); }
    catch (e: any) { snack(e.message, true); }
  };
  const changePassword = async () => {
    if (pw.next !== pw.confirm) { snack("Passwords must match.", true); return; }
    if (pw.next.length < 8) { snack("Password must be between 8 and 63 characters", true); return; }
    try {
      await put("/api/settings/users/password", { old_password: pw.old, new_password: pw.next, confirm_password: pw.confirm });
      snack("Changed Root Password");
      setPw({ old: "", next: "", confirm: "" });
    } catch (e: any) { snack(e.message, true); }
  };

  return (
    <div className="page">
      <PageTabs items={settingsTabs} />
      <Card title="Appearance">
        <div className="row between wrap">
          <div>
            <div>Dark mode</div>
            <div className="muted small">Saved on this WiFi Pineapple and applied to every browser that opens the UI.</div>
          </div>
          <Toggle checked={theme === "dark"} label={theme === "dark" ? "On" : "Off"}
            onChange={(v) => { setTheme(v ? "dark" : "light").catch(() => snack("Could not save the theme", true)); }} />
        </div>
      </Card>
      <div className="grid grid-2">
        <Card title="Password & Timezone">
          <Field label="Current Password" value={pw.old} onChange={(v) => setPw({ ...pw, old: v })} type="password" />
          <Field label="New Password" value={pw.next} onChange={(v) => setPw({ ...pw, next: v })} type="password" />
          <Field label="Confirm New Password" value={pw.confirm} onChange={(v) => setPw({ ...pw, confirm: v })} type="password" />
          <div className="row"><button className="btn btn-primary" onClick={changePassword}>Change Password</button></div>
          <div className="divider" />
          <Field label="Timezone" value={tz} onChange={setTz} options={[
            "UTC","Europe/London","Europe/Berlin","Europe/Paris","America/New_York","America/Chicago",
            "America/Denver","America/Los_Angeles","Asia/Tokyo","Asia/Shanghai","Australia/Sydney",
          ].map((z) => ({ value: z, label: z }))} />
          <div className="row wrap">
            <button className="btn btn-primary" onClick={saveTz}>Save Timezone</button>
            <button className="btn" onClick={syncTime}>Sync Browser Time</button>
          </div>
        </Card>

        <Card title="Button Script">
          <Field label="Script" value={script} onChange={setScript} textarea rows={14} />
          <div className="row end"><button className="btn btn-primary" onClick={saveScript}>Save Script</button></div>
        </Card>
      </div>

      <div className="grid grid-2">
        <Card title="Storage">
          <div className="table-wrap">
            <table className="mat">
              <thead><tr><th>Filesystem</th><th>Format</th><th>Size</th><th>Used</th><th>Available</th><th>Use %</th><th>Mounted on</th></tr></thead>
              <tbody>
                {resources.length === 0 ? <tr className="empty-row"><td colSpan={7}>No filesystems</td></tr> : resources.map((r) => (
                  <tr key={r.mount}><td>{r.filesystem}</td><td>{r.format}</td><td>{bytes(r.size)}</td>
                    <td>{bytes(r.used)}</td><td>{bytes(r.available)}</td><td>{r.usep}</td><td>{r.mount}</td></tr>
                ))}
              </tbody>
            </table>
          </div>
        </Card>
        <Card title="USB Devices">
          {!usb.trim() ? <Empty>No USB devices</Empty> : (
            <div className="table-wrap">
              <table className="mat">
                <thead><tr><th>Bus</th><th>Device</th><th>ID:VID</th><th>Name</th></tr></thead>
                <tbody>
                  {usb.split("\n").filter(Boolean).map((line, i) => {
                    const m = line.match(/Bus (\d+) Device (\d+): ID ([0-9a-f:]+) (.*)/i);
                    return m ? <tr key={i}><td>{m[1]}</td><td>{m[2]}</td><td className="monospace">{m[3]}</td><td>{m[4]}</td></tr>
                      : <tr key={i}><td colSpan={4} className="monospace small">{line}</td></tr>;
                  })}
                </tbody>
              </table>
            </div>
          )}
        </Card>
      </div>
    </div>
  );
}

export function SettingsNetworkingPage() {
  const snack = useSnack();
  const [interfaces, setInterfaces] = useState<any[]>([]);
  const [routes, setRoutes] = useState("");
  const [egress, setEgress] = useState(false);
  const [reconIfaces, setReconIfaces] = useState<any[]>([]);
  const [reconIface, setReconIface] = useState("");
  const [clientStatus, setClientStatus] = useState<any>(null);
  const [scanResults, setScanResults] = useState<any[]>([]);
  const [scanning, setScanning] = useState(false);
  const [scanned, setScanned] = useState(false);
  const [connecting, setConnecting] = useState(false);
  const [selectedAp, setSelectedAp] = useState<any>(null);
  const [password, setPassword] = useState("");
  const [hostname, setHostname] = useState("");
  const [firewall, setFirewall] = useState<any>({ allowAll: false, allowOpen: false, allowEvil: false, allowWan: false });
  const [eth, setEth] = useState<any>(null);

  const load = async () => {
    try { setInterfaces(await get<any[]>("/api/settings/networking/interfaces")); } catch { /* ignore */ }
    try { setRoutes((await get<{ routes: string }>("/api/settings/networking/routes")).routes); } catch { /* ignore */ }
    try { setEgress((await get<{ enabled: boolean }>("/api/settings/networking/egress")).enabled); } catch { /* ignore */ }
    try {
      const r = await get<{ interfaces: any[] }>("/api/settings/networking/recon/interfaces");
      setReconIfaces(r.interfaces || []);
    } catch { /* ignore */ }
    try { setReconIface((await get<{ interface: string }>("/api/settings/networking/recon/interface")).interface); } catch { /* ignore */ }
    try { setClientStatus(await get("/api/settings/networking/clientmode/status")); } catch { /* ignore */ }
    try { setHostname((await get<{ hostname: string }>("/api/settings/management/hostname")).hostname); } catch { /* ignore */ }
    try { setFirewall(await get("/api/settings/management/firewall")); } catch { /* ignore */ }
    try { setEth(await get("/api/settings/networking/ethernet")); } catch { setEth(null); }
  };
  useEffect(() => { document.title = "WiFi Pineapple"; load(); }, []);

  const saveRecon = async () => {
    try { await put("/api/settings/networking/recon/interface", { interface: reconIface }); snack("Updated Recon Interface"); }
    catch (e: any) { snack(e.message, true); }
  };
  const saveEgress = async (v: boolean) => {
    setEgress(v);
    try { await put("/api/settings/networking/egress", { enabled: v }); snack("NAT settings saved"); }
    catch (e: any) { snack(e.message, true); }
  };
  const saveHost = async () => {
    try { await put("/api/settings/management/hostname", { hostname }); snack("Hostname saved"); }
    catch (e: any) { snack(e.message, true); }
  };
  const saveFirewall = async (next: any) => {
    setFirewall(next);
    try { await put("/api/settings/management/firewall", next); snack("Firewall saved"); }
    catch (e: any) { snack(e.message, true); }
  };
  const scan = async () => {
    setScanning(true);
    setScanned(false);
    try {
      const r = await post<{ results: any[] }>("/api/settings/networking/clientmode/scan", {});
      setScanResults(r.results || []);
      if (!selectedAp && r.results?.length) setSelectedAp(r.results[0]);
      setScanned(true);
    } catch (e: any) {
      snack(e.message, true);
      setScanned(true);
    } finally {
      setScanning(false);
    }
  };
  const connect = async () => {
    if (!selectedAp || connecting) return;
    setConnecting(true);
    try {
      const r = await post<{ success: boolean; warning?: string }>("/api/settings/networking/clientmode/connect", {
        ssid: selectedAp.ssid, bssid: selectedAp.bssid, channel: selectedAp.channel,
        password: password || selectedAp.password, encryption: selectedAp.encryption,
        hidden: !!selectedAp.hidden, interface: "wlan2",
      });
      snack(r.warning || "Client Mode Connected", !!r.warning);
      await load();
    } catch (e: any) {
      snack(e.message, true);
    } finally {
      setConnecting(false);
    }
  };
  const disconnect = async () => {
    try { await post("/api/settings/networking/clientmode/disconnect", {}); snack("Client Mode Disconnected"); load(); }
    catch (e: any) { snack(e.message, true); }
  };

  const routeRows = routes.split("\n").slice(2).map((l) => l.trim().split(/\s+/)).filter((r) => r.length >= 8);

  return (
    <div className="page">
      <PageTabs items={settingsTabs} />
      <div className="grid grid-2">
        <Card title="Client Mode">
          <div className="row between">
            <div className="muted small">{clientStatus?.connected ? `Connected to ${clientStatus.ssid}` : "Not connected"}</div>
            <button className="icon-button" onClick={load}><Icon name="refresh" /></button>
          </div>
          <div className="row">
            <Field label="Interface" value="wlan2" onChange={() => {}} options={[{ value: "wlan2", label: "wlan2" }]} />
            <button className="btn btn-primary" onClick={scan} disabled={scanning}>
              {scanning ? "Scanning…" : "Scan"}
            </button>
          </div>
          {scanning && (
            <div className="scan-status">
              <span className="spinner" style={{ width: 18, height: 18, borderWidth: 2 }} />
              Scanning for nearby networks…
            </div>
          )}
          {!scanning && scanned && scanResults.length === 0 && (
            <div className="empty" style={{ padding: "14px 0" }}>No networks found.</div>
          )}
          {!scanning && scanResults.length > 0 && (
            <div className="table-wrap" style={{ maxHeight: 200, overflow: "auto" }}>
              <table className="mat">
                <thead><tr><th>SSID</th><th>Signal</th><th>Security</th></tr></thead>
                <tbody>{scanResults.map((a, i) => (
                  <tr key={i} className="clickable" onClick={() => { setSelectedAp(a); setPassword(""); }}>
                    <td>{selectedAp === a ? <b>{a.ssid}</b> : a.ssid}</td><td>{a.signal}</td><td>{a.encryption}</td>
                  </tr>
                ))}</tbody>
              </table>
            </div>
          )}
          {selectedAp && <Field label="Password" value={password} onChange={setPassword} type="password" />}
          {connecting && (
            <div className="scan-status">
              <span className="spinner" style={{ width: 18, height: 18, borderWidth: 2 }} />
              Connecting to {selectedAp?.ssid || "network"}… This can take up to a minute.
            </div>
          )}
          <div className="row end">
            {clientStatus?.connected
              ? <button className="btn btn-danger" onClick={disconnect} disabled={connecting}>Disconnect</button>
              : <button className="btn btn-primary" onClick={connect} disabled={!selectedAp || connecting}>
                  {connecting ? "Connecting…" : "Connect"}
                </button>}
          </div>
        </Card>

        <Card title="Recon Wireless Interface">
          <div className="row">
            <Field label="Select Recon Interface" value={reconIface} onChange={setReconIface}
              options={reconIfaces.map((i) => ({ value: i.interface, label: `${i.interface} (${i.name}, ${i.band === 2 ? "2.4+5GHz" : i.band === 1 ? "5GHz" : "2.4GHz"})` }))} />
            <button className="btn btn-primary" onClick={saveRecon}>Save</button>
          </div>
        </Card>
      </div>

      <Card title="Interfaces">
        <div className="table-wrap">
          <table className="mat">
            <thead><tr><th>Name</th><th>IP Address</th><th>MAC Address</th><th>Flags</th></tr></thead>
            <tbody>
              {interfaces.map((i) => (
                <tr key={i.name}><td>{i.name}</td>
                  <td>{i.addrs?.length ? i.addrs.map((a: any) => a.addr).join(", ") : "No IP Address"}</td>
                  <td className="monospace">{i.hardwareaddr || "—"}</td>
                  <td>{i.flags?.join(", ")}</td></tr>
              ))}
            </tbody>
          </table>
        </div>
      </Card>

      <div className="grid grid-2">
        <Card title="Management">
          <Field label="Hostname" value={hostname} onChange={setHostname} />
          <div className="row end"><button className="btn btn-primary" onClick={saveHost}>Save</button></div>
          <div className="divider" />
          <div className="stack">
            <Toggle checked={!!firewall.allowAll} onChange={(v) => saveFirewall({ ...firewall, allowAll: v })} label="Allow management from all interfaces" />
            <Toggle checked={!!firewall.allowOpen} onChange={(v) => saveFirewall({ ...firewall, allowOpen: v })} label="Allow management from the open AP" />
            <Toggle checked={!!firewall.allowEvil} onChange={(v) => saveFirewall({ ...firewall, allowEvil: v })} label="Allow management from evil APs" />
            <Toggle checked={!!firewall.allowWan} onChange={(v) => saveFirewall({ ...firewall, allowWan: v })} label="Allow management from WAN" />
          </div>
          <div className="divider" />
          <p className="muted small">Management access and WAN exposure are enforced by the MK7OSS firewall helpers.</p>
        </Card>

        <Card title="Network">
          <Toggle checked={egress} onChange={saveEgress} label="Enable NAT / client egress" />
          <div className="divider" />
          <div className="small muted">Ethernet</div>
          {eth ? (
            <div className="kv" style={{ marginTop: 6 }}>
              <span className="k">Interface</span><span>{eth.interface}</span>
              <span className="k">IP</span><span>{eth.ip}</span>
              <span className="k">DHCP</span><span>{eth.dhcp ? "Yes" : "No"}</span>
            </div>
          ) : <div className="muted small">No such interface</div>}
        </Card>
      </div>

      <Card title="Routes">
        <div className="table-wrap">
          <table className="mat">
            <thead><tr><th>Destination</th><th>Gateway</th><th>Genmask</th><th>Flags</th><th>Metric</th><th>Ref</th><th>Use</th><th>Iface</th></tr></thead>
            <tbody>
              {routeRows.length === 0 ? <tr className="empty-row"><td colSpan={8}>No routes</td></tr> : routeRows.map((r, i) => (
                <tr key={i}>{r.slice(0, 8).map((c, j) => <td key={j}>{c}</td>)}</tr>
              ))}
            </tbody>
          </table>
        </div>
      </Card>
    </div>
  );
}

export function SettingsWifiPage() {
  const snack = useSnack();
  const [mgmt, setMgmt] = useState<any>(null);
  const [open, setOpen] = useState<any>(null);
  const [wpa, setWpa] = useState<any>(null);
  const [ent, setEnt] = useState<any>(null);

  useEffect(() => {
    document.title = "WiFi Pineapple";
    get("/api/settings/networking/ap/management").then(setMgmt).catch(() => {});
    get("/api/settings/networking/ap/open").then(setOpen).catch(() => {});
    get("/api/settings/networking/ap/wpa").then(setWpa).catch(() => {});
    get("/api/pineap/enterprise/settings").then(setEnt).catch(() => {});
  }, []);
  const save = async (path: string, value: any, msg: string) => {
    try { await put(path, value); snack(msg); } catch (e: any) { snack(e.message, true); }
  };
  return (
    <div className="page">
      <PageTabs items={settingsTabs} />
      <div className="grid grid-2">
        <Card title="Management Access Point">
          {mgmt && <>
            <Field label="SSID" value={mgmt.ssid || ""} onChange={(v) => setMgmt({ ...mgmt, ssid: v })} />
            <Field label="BSSID" value={mgmt.bssid || ""} onChange={(v) => setMgmt({ ...mgmt, bssid: v })} />
            <Field label="Password" value={mgmt.password || ""} onChange={(v) => setMgmt({ ...mgmt, password: v })} type="password" />
            <div className="toggle-row">
              <Toggle checked={!!mgmt.enabled} onChange={(v) => setMgmt({ ...mgmt, enabled: v })} label="Enabled" />
              <Toggle checked={!!mgmt.hidden} onChange={(v) => setMgmt({ ...mgmt, hidden: v })} label="Hidden" />
            </div>
            <div className="row end"><button className="btn btn-primary" onClick={() => save("/api/settings/networking/ap/management", mgmt, "Saved Management Settings")}>Save</button></div>
          </>}
        </Card>
        <Card title="Open Access Point">
          {open && <>
            <Field label="SSID" value={open.ssid || ""} onChange={(v) => setOpen({ ...open, ssid: v })} />
            <Field label="BSSID" value={open.bssid || ""} onChange={(v) => setOpen({ ...open, bssid: v })} />
            <div className="row"><Field label="Channel" value={String(open.channel ?? "")} onChange={(v) => setOpen({ ...open, channel: Number(v) })} />
              <Field label="Country" value={open.country || "US"} onChange={(v) => setOpen({ ...open, country: v })} /></div>
            <div className="toggle-row">
              <Toggle checked={!!open.enabled} onChange={(v) => setOpen({ ...open, enabled: v })} label="Enabled" />
              <Toggle checked={!!open.hidden} onChange={(v) => setOpen({ ...open, hidden: v })} label="Hidden" />
            </div>
            <div className="row end"><button className="btn btn-primary" onClick={() => save("/api/settings/networking/ap/open", open, "Saved Open Settings")}>Save</button></div>
          </>}
        </Card>
        <Card title="Evil WPA Access Point">
          {wpa && <>
            <Field label="SSID" value={wpa.ssid || ""} onChange={(v) => setWpa({ ...wpa, ssid: v })} />
            <Field label="Password" value={wpa.password || ""} onChange={(v) => setWpa({ ...wpa, password: v })} type="password" />
            <div className="toggle-row">
              <Toggle checked={!!wpa.enabled} onChange={(v) => setWpa({ ...wpa, enabled: v })} label="Enabled" />
              <Toggle checked={!!wpa.capture_handshakes} onChange={(v) => setWpa({ ...wpa, capture_handshakes: v })} label="Capture handshakes" />
            </div>
            <div className="row end"><button className="btn btn-primary" onClick={() => save("/api/settings/networking/ap/wpa", wpa, "Saved WPA Settings")}>Save</button></div>
          </>}
        </Card>
        <Card title="Evil Enterprise Access Point">
          {ent && <>
            <Field label="SSID" value={ent.ssid || ""} onChange={(v) => setEnt({ ...ent, ssid: v })} />
            <div className="toggle-row">
              <Toggle checked={!!ent.enabled} onChange={(v) => setEnt({ ...ent, enabled: v })} label="Enabled" />
              <Toggle checked={!!ent.associations} onChange={(v) => setEnt({ ...ent, associations: v })} label="Allow associations" />
            </div>
            <div className="row end"><button className="btn btn-primary" onClick={() => save("/api/pineap/enterprise/settings", ent, "Enterprise Settings Saved")}>Save</button></div>
          </>}
        </Card>
      </div>
    </div>
  );
}

const ledModes = ["default-on", "off", "heartbeat", "timer", "netdev", "phy1rx", "phy1tx"];

export function SettingsLedPage() {
  const snack = useSnack();
  const [leds, setLeds] = useState<any[]>([]);
  const [modes, setModes] = useState<Record<string, string>>({});
  const load = async () => {
    try {
      const r = await get<{ LEDs: any[] }>("/api/settings/leds");
      setLeds(r.LEDs || []);
      setModes(Object.fromEntries((r.LEDs || []).map((l: any) => [l.id, l.trigger])));
    } catch { /* ignore */ }
  };
  useEffect(() => { document.title = "WiFi Pineapple"; load(); }, []);
  const setLed = async (id: string) => {
    try { await put("/api/settings/leds", { id, trigger: modes[id] }); snack("LED settings saved"); load(); }
    catch (e: any) { snack(e.message, true); }
  };
  return (
    <div className="page">
      <PageTabs items={settingsTabs} />
      <Card title="LED Configuration" intro="Configure the LEDs on your WiFi Pineapple and change how the LEDs are used. Each LED can be configured to remain always on, always off, blink with a heartbeat indicating system load, or blink based on network traffic." />
      <div className="grid grid-3">
        {leds.map((l) => (
          <Card key={l.id} title={l.name}>
            <Field label="LED Mode" value={modes[l.id] || "off"} onChange={(v) => setModes({ ...modes, [l.id]: v })}
              options={ledModes.map((m) => ({ value: m, label: m === "default-on" ? "Always On" : m === "off" ? "Always Off" : m }))} />
            <button className="btn btn-primary" onClick={() => setLed(l.id)}>Set LED</button>
          </Card>
        ))}
      </div>
    </div>
  );
}

type UpdateInfo = {
  available: boolean; channel?: string; currentVersion?: string;
  tag?: string; version?: string; notes?: string; publishedAt?: string;
  asset?: string; size?: number; sha256?: string;
};

export function SettingsAdvancedPage() {
  const snack = useSnack();
  const [channel, setChannel] = useState("stable");
  const [update, setUpdate] = useState<UpdateInfo | null>(null);
  const [checking, setChecking] = useState(false);
  const [downloading, setDownloading] = useState(false);
  const [diag, setDiag] = useState<{ completed: boolean; output: string }>({ completed: false, output: "" });
  const [dinfo, setDinfo] = useState("");
  const fw = useRef<HTMLInputElement>(null);

  useEffect(() => {
    document.title = "WiFi Pineapple";
    get<{ channel: string }>("/api/settings/update/channel").then((r) => setChannel(r.channel)).catch(() => {});
    get<{ completed: boolean; output: string }>("/api/settings/diagnostics/status").then(setDiag).catch(() => {});
    get<string>("/api/settings/developer/dinfo").then((r) => setDinfo(typeof r === "string" ? r : "")).catch(() => {});
  }, []);
  useInterval(async () => {
    try { setDiag(await get("/api/settings/diagnostics/status")); } catch { /* ignore */ }
  }, 3000);

  const startDiag = async () => {
    try { await post("/api/settings/diagnostics/start", {}); snack("Diagnostics started"); }
    catch (e: any) { snack(e.message, true); }
  };
  const saveChannel = async () => {
    try { await put("/api/settings/update/channel", { channel }); snack("Update channel saved"); setUpdate(null); }
    catch (e: any) { snack(e.message, true); }
  };
  const checkUpdates = async () => {
    setChecking(true);
    try {
      const r = await get<UpdateInfo>("/api/settings/update/refresh");
      setUpdate(r);
      snack(r.available ? `Update available: ${r.version || r.tag}` : `No firmware available on ${r.channel || channel}`);
    } catch (e: any) {
      setUpdate(null);
      snack(e.message || "Update check failed", true);
    } finally {
      setChecking(false);
    }
  };
  const installUpdate = async () => {
    if (!update?.available) return;
    if (!window.confirm(`Download and install ${update.version || update.tag}?\n\nThe device will reboot when the update starts.`)) return;
    setDownloading(true);
    try {
      await post("/api/settings/update/download", {});
      snack("Firmware downloaded — installing…");
      await post("/api/settings/update/apply", null);
    } catch (e: any) {
      setDownloading(false);
      snack(e.message, true);
    }
  };
  const uploadFirmware = async () => {
    const f = fw.current?.files?.[0];
    if (!f) { snack("Choose a firmware file", true); return; }
    const fd = new FormData();
    fd.append("firmware", f, f.name);
    try { await api("/api/settings/firmware/update", { method: "PUT", body: fd }); snack("Firmware uploaded"); }
    catch (e: any) { snack(e.message, true); }
  };
  const applyFirmware = async () => {
    if (!window.confirm("Start the firmware upgrade now?")) return;
    try { await post("/api/settings/update/apply", null); snack("Starting upgrade…"); }
    catch (e: any) { snack(e.message, true); }
  };
  const oui = async () => {
    try { await post("/api/settings/ui/oui/download", {}); snack("OUI download started"); }
    catch (e: any) { snack(e.message, true); }
  };
  const reboot = async () => {
    if (!window.confirm("Reboot the WiFi Pineapple?")) return;
    try { await post("/api/reboot", {}); snack("Rebooting…"); } catch (e: any) { snack(e.message, true); }
  };

  return (
    <div className="page">
      <PageTabs items={settingsTabs} />
      <div className="grid grid-2">
        <Card title="Firmware">
          <Field label="Update Channel" value={channel} onChange={(v) => { setChannel(v); setUpdate(null); }}
            options={[{ value: "stable", label: "Stable" }, { value: "alpha", label: "Alpha" }]} />
          <div className="row wrap">
            <button className="btn" onClick={saveChannel}>Save Channel</button>
            <button className="btn btn-primary" onClick={checkUpdates} disabled={checking || downloading}>
              {checking ? "Checking…" : "Check for Updates"}
            </button>
          </div>
          {update?.available && (
            <div className="update-box">
              <div className="update-title">{update.version || update.tag}</div>
              <div className="muted small">
                {update.channel} channel
                {update.size ? ` · ${bytes(update.size)}` : ""}
                {update.publishedAt ? ` · ${new Date(update.publishedAt).toLocaleDateString()}` : ""}
              </div>
              {update.notes && <pre className="code-block update-notes">{update.notes}</pre>}
              {update.sha256 && <div className="muted small monospace update-sha">SHA256: {update.sha256}</div>}
              <div className="row end" style={{ marginTop: 10 }}>
                <button className="btn btn-primary" onClick={installUpdate} disabled={downloading}>
                  {downloading ? "Downloading…" : "Download & Install"}
                </button>
              </div>
            </div>
          )}
          {update && !update.available && (
            <div className="update-box muted">No firmware available on the {update.channel || channel} channel.</div>
          )}
          <div className="divider" />
          <div className="small muted" style={{ marginBottom: 6 }}>Local firmware</div>
          <div className="stack">
            <input ref={fw} type="file" accept=".bin" />
            <div className="row"><button className="btn" onClick={uploadFirmware}>Upload Firmware</button>
              <button className="btn btn-primary" onClick={applyFirmware}>Install Firmware</button></div>
          </div>
        </Card>
        <Card title="Diagnostics">
          <div className="row"><button className="btn btn-primary" onClick={startDiag}>Start Diagnostics</button>
            <span className={"pill " + (diag.completed ? "green" : "")}>{diag.completed ? "Completed" : "Idle"}</span></div>
          <pre className="monospace code-block" style={{ maxHeight: 260, fontSize: 11 }}>{diag.output || "No diagnostics output yet."}</pre>
        </Card>
      </div>

      <div className="grid grid-2">
        <Card title="Developer">
          <div className="row wrap">
            <button className="btn" onClick={oui}>Download OUI Database</button>
            <button className="btn" onClick={() => window.open(apiUrl("/api/settings/developer/dinfo"), "_blank")}>Device Info</button>
          </div>
          <pre className="monospace code-block" style={{ maxHeight: 220, fontSize: 11 }}>{dinfo || "No device info"}</pre>
        </Card>
        <Card title="Maintenance">
          <p className="muted small">Restart the device to apply network or kernel-level changes. Firmware uploads are available above.</p>
          <div className="row"><button className="btn btn-danger" onClick={reboot}>Reboot Device</button></div>
        </Card>
      </div>
    </div>
  );
}

export function SettingsHelpPage() {
  return (
    <div className="page">
      <PageTabs items={settingsTabs} />
      <Card title="Help">
        <p>WiFi Pineapple Mark VII — MK7OSS documentation and support:</p>
        <ul>
          <li><a href="https://github.com/Epickitrolaz/mk7oss" target="_blank" rel="noreferrer">MK7OSS source and documentation</a></li>
          <li><a href="https://github.com/Epickitrolaz/mk7oss/issues" target="_blank" rel="noreferrer">Report an issue</a></li>
        </ul>
        <div className="divider" />
        <p className="muted small">This interface is an independent reimplementation of the Mark VII web UI. API-compatible with firmware 2.1.3.</p>
      </Card>
    </div>
  );
}
