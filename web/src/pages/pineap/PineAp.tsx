import { useEffect, useMemo, useState } from "react";
import { Link } from "react-router-dom";
import { del, get, post, put, b64encode } from "../../api";
import {
  Card, Dialog, Empty, Field, Icon, PageTabs, Toggle, useInterval, useSnack, PineappleMark,
} from "../../components";

const tabs = [
  { key: "pineap", label: "PineAP", icon: "wifi", to: "/pineap" },
  { key: "open", label: "Open AP", icon: "public", to: "/pineap/open" },
  { key: "wpa", label: "Evil WPA", icon: "vpn_key", to: "/pineap/aps" },
  { key: "enterprise", label: "Enterprise", icon: "business", to: "/pineap/enterprise" },
  { key: "impersonation", label: "Impersonation", icon: "control_point_duplicate", to: "/pineap/impersonation" },
  { key: "clients", label: "Clients", icon: "people", to: "/pineap/clients" },
  { key: "filtering", label: "Filtering", icon: "filter_list", to: "/pineap/filtering" },
];

type PineApSettings = {
  mode: string;
  settings: {
    autostart: boolean; karma: boolean; beacon_responses: boolean; capture_ssids: boolean;
    broadcast_ssid_pool: boolean; broadcast_ssid_pool_random: boolean; logging: boolean;
    connect_notifications: boolean; disconnect_notifications: boolean; evil_ap_handshakes: boolean;
    ap_channel: string; pineap_mac: string; pineap_interface: string;
  };
};

function usePineApSettings() {
  const [data, setData] = useState<PineApSettings | null>(null);
  const load = async () => {
    try { setData(await get<PineApSettings>("/api/pineap/settings")); } catch { /* ignore */ }
  };
  useEffect(() => { load(); }, []);
  return { data, setData, load };
}

function SummaryCards({ ssids, clients, handshakes }: { ssids: number; clients: number; handshakes: number }) {
  return (
    <div className="grid grid-3">
      <div className="card metric-card"><div className="metric-title">Total SSIDs in Pool</div>
        <div className="metric-row"><div className="metric"><span className="metric-value">{ssids}</span></div></div></div>
      <div className="card metric-card"><div className="metric-title">Clients Connected</div>
        <div className="metric-row"><div className="metric"><span className="metric-value">{clients}</span></div></div></div>
      <div className="card metric-card"><div className="metric-title">Handshakes Captured</div>
        <div className="metric-row"><div className="metric"><span className="metric-value">{handshakes}</span></div></div></div>
    </div>
  );
}

function useCounts() {
  const [ssids, setSsids] = useState(0);
  const [clients, setClients] = useState(0);
  const [handshakes, setHandshakes] = useState(0);
  const load = async () => {
    try {
      const s = await get<{ ssids: string }>("/api/pineap/ssids");
      setSsids((s.ssids || "").split("\n").filter(Boolean).length);
    } catch { /* ignore */ }
    try {
      const c = await get<string>("/api/pineap/clients/count");
      setClients(Number(c) || 0);
    } catch { /* ignore */ }
    try {
      const h = await get<{ handshakes: any[] | null }>("/api/pineap/handshakes");
      setHandshakes(Array.isArray(h.handshakes) ? h.handshakes.length : 0);
    } catch { /* ignore */ }
  };
  useEffect(() => { load(); }, []);
  useInterval(load, 8000);
  return { ssids, clients, handshakes, load };
}

export function PineApHome() {
  const { data, load } = usePineApSettings();
  const counts = useCounts();
  const snack = useSnack();
  const [mode, setMode] = useState("advanced");
  const [s, setS] = useState<PineApSettings["settings"] | null>(null);
  useEffect(() => {
    if (data) { setMode(data.mode || "advanced"); setS(data.settings); }
  }, [data]);

  const save = async () => {
    if (!s) return;
    try {
      await put("/api/pineap/settings", { mode, settings: s });
      snack("Settings Saved");
      load();
    } catch (e: any) { snack(e.message, true); }
  };

  const features = s ? [
    ["Karma", s.karma], ["Beacon Responses", s.beacon_responses], ["Capture SSIDs", s.capture_ssids],
    ["Broadcast SSID Pool", s.broadcast_ssid_pool], ["Logging", s.logging], ["Connect Notifications", s.connect_notifications],
    ["Disconnect Notifications", s.disconnect_notifications],
  ] : [];

  return (
    <div className="page">
      <PageTabs items={tabs} />
      <SummaryCards {...counts} />
      <div className="grid grid-2" style={{ marginTop: 16 }}>
        <Card title="PineAP">
          <div className="card-intro">Configure the general behavior of PineAP.</div>
          <div className="segmented" style={{ width: "100%", marginBottom: 16 }}>
            {["passive", "active", "advanced"].map((m) => (
              <button key={m} className={mode === m ? "active" : ""} style={{ flex: 1 }}
                onClick={() => setMode(m)}>{m[0].toUpperCase() + m.slice(1)}</button>
            ))}
          </div>
          {mode === "advanced" && s ? (
            <div className="stack">
              <Toggle checked={s.karma} onChange={(v) => setS({ ...s, karma: v })} label="Karma" />
              <Toggle checked={s.beacon_responses} onChange={(v) => setS({ ...s, beacon_responses: v })} label="Beacon Responses" />
              <Toggle checked={s.capture_ssids} onChange={(v) => setS({ ...s, capture_ssids: v })} label="Capture SSIDs" />
              <Toggle checked={s.broadcast_ssid_pool} onChange={(v) => setS({ ...s, broadcast_ssid_pool: v })} label="Broadcast SSID Pool" />
              <Toggle checked={s.broadcast_ssid_pool_random} onChange={(v) => setS({ ...s, broadcast_ssid_pool_random: v })} label="Randomize Broadcast SSIDs" />
              <Toggle checked={s.logging} onChange={(v) => setS({ ...s, logging: v })} label="Logging" />
              <Toggle checked={s.connect_notifications} onChange={(v) => setS({ ...s, connect_notifications: v })} label="Connect Notifications" />
              <Toggle checked={s.disconnect_notifications} onChange={(v) => setS({ ...s, disconnect_notifications: v })} label="Disconnect Notifications" />
              <div className="row"><Field label="Channel" value={s.ap_channel} onChange={(v) => setS({ ...s, ap_channel: v })} />
                <Field label="Interface" value={s.pineap_interface} onChange={(v) => setS({ ...s, pineap_interface: v })} /></div>
              <div className="row end"><button className="btn btn-primary" onClick={save}>Save</button></div>
            </div>
          ) : (
            <div className="stack">
              <div className="muted">In {mode} mode, the following PineAP features are enabled:</div>
              <ul>{features.map(([name, on]) => <li key={String(name)} className={on ? "" : "muted"}>{String(name)}{on ? "" : " (disabled)"}</li>)}</ul>
              <div className="row end"><button className="btn btn-primary" onClick={save}>Save</button></div>
            </div>
          )}
        </Card>
        <Card title="Status">
          <div className="muted small">PineAP Access Points</div>
          <div className="divider" />
          {[
            ["Filters", "Connections to any SSID not in the filter list are allowed. Connections from any client not in the filter list are allowed.", "/pineap/filtering"],
            ["PineAP Open AP", "The Open Access Point is visible.", "/pineap/open"],
            ["Evil WPA", "The Evil WPA Access Point is disabled.", "/pineap/aps"],
            ["Evil Enterprise", "The Evil Enterprise Access Point is disabled.", "/pineap/enterprise"],
          ].map(([title, text, to]) => (
            <div key={String(title)} style={{ marginBottom: 14 }}>
              <div className="row between"><b>{title}</b><Link className="btn btn-small" style={{ border: "1px solid var(--divider)" }} to={String(to)}>Configure</Link></div>
              <div className="muted small" style={{ marginTop: 4 }}>{text}</div>
              <div className="divider" />
            </div>
          ))}
        </Card>
      </div>
    </div>
  );
}

export function OpenApPage() {
  const snack = useSnack();
  const [form, setForm] = useState<any>(null);
  const [s, setS] = useState<PineApSettings | null>(null);
  const [impersonate, setImpersonate] = useState(false);
  useEffect(() => {
    (async () => {
      try { setForm(await get("/api/settings/networking/ap/open")); } catch { /* ignore */ }
      try { setS(await get<PineApSettings>("/api/pineap/settings")); } catch { /* ignore */ }
    })();
  }, []);
  useEffect(() => { if (s) setImpersonate(!!s.settings.karma); }, [s]);
  if (!form) return <div className="page"><PageTabs items={tabs} /><Empty>Loading…</Empty></div>;
  const ch = (k: string, v: any) => setForm({ ...form, [k]: v });
  const save = async () => {
    try {
      await put("/api/settings/networking/ap/open", {
        ssid: form.ssid, bssid: form.bssid, country: form.country, channel: form.channel,
        hidden: !!form.hidden, enabled: !!form.enabled,
      });
      if (s) {
        await put("/api/pineap/settings", { mode: s.mode, settings: { ...s.settings, karma: impersonate } });
      }
      snack("Saved Open Settings");
    } catch (e: any) { snack(e.message, true); }
  };
  return (
    <div className="page">
      <PageTabs items={tabs} />
      <Card title="Open Access Point">
        <div className="card-intro">
          The Open AP is advertised without encryption. When client association is enabled, any client not in the
          <Link to="/pineap/filtering"> filter configuration </Link> may connect to any SSID not in the filter configuration.
        </div>
        <div className="grid grid-2">
          <Field label="SSID" value={form.ssid || ""} onChange={(v) => ch("ssid", v)} />
          <Field label="BSSID" value={form.bssid || ""} onChange={(v) => ch("bssid", v)} />
          <Field label="Channel" value={String(form.channel ?? "")} onChange={(v) => ch("channel", Number(v))} />
          <Field label="Country" value={form.country || "US"} onChange={(v) => ch("country", v)} />
        </div>
        <div className="stack" style={{ marginTop: 6 }}>
          <Toggle checked={!!form.enabled} onChange={(v) => ch("enabled", v)} label="Enabled" />
          <Toggle checked={!!form.hidden} onChange={(v) => ch("hidden", v)} label="Hidden" />
          <Toggle checked={impersonate} onChange={setImpersonate} label="Respond to all probe requests (impersonate all networks)" />
        </div>
        <p className="muted small">When enabled, this access point will be advertised, and SSIDs from the Spoofed SSID Pool will be advertised, and clients not in the denied client filter list will be able to connect to any SSID not in the SSID filter.</p>
        <div className="row end"><button className="btn btn-primary" onClick={save}>Save</button></div>
      </Card>
    </div>
  );
}

export function EvilWpaPage() {
  const snack = useSnack();
  const [form, setForm] = useState<any>(null);
  useEffect(() => { get("/api/settings/networking/ap/wpa").then(setForm).catch(() => {}); }, []);
  if (!form) return <div className="page"><PageTabs items={tabs} /><Empty>Loading…</Empty></div>;
  const ch = (k: string, v: any) => setForm({ ...form, [k]: v });
  const save = async () => {
    try {
      await put("/api/settings/networking/ap/wpa", form);
      snack("Saved WPA Settings");
    } catch (e: any) { snack(e.message, true); }
  };
  return (
    <div className="page">
      <PageTabs items={tabs} />
      <Card title="Evil WPA Access Point">
        <div className="grid grid-2">
          <Field label="SSID" value={form.ssid || ""} onChange={(v) => ch("ssid", v)} />
          <Field label="BSSID" value={form.bssid || ""} onChange={(v) => ch("bssid", v)} />
          <Field label="Authentication" value={form.auth || "psk2+ccmp"} onChange={(v) => ch("auth", v)}
            options={[{ value: "psk2+ccmp", label: "WPA2 PSK (CCMP)" }, { value: "psk+ccmp", label: "WPA PSK (CCMP)" }, { value: "mixed-psk", label: "WPA/WPA2 Mixed" }]} />
          <Field label="Password" value={form.password || ""} onChange={(v) => ch("password", v)} type="password" />
          <Field label="Confirm Password" value={form.confirm_password || ""} onChange={(v) => ch("confirm_password", v)} type="password" />
        </div>
        <div className="stack">
          <Toggle checked={!!form.enabled} onChange={(v) => ch("enabled", v)} label="Enabled" />
          <Toggle checked={!!form.hidden} onChange={(v) => ch("hidden", v)} label="Hidden" />
          <Toggle checked={!!form.capture_handshakes} onChange={(v) => ch("capture_handshakes", v)} label="Capture handshakes" />
        </div>
        <div className="row end"><button className="btn btn-primary" onClick={save}>Save</button></div>
      </Card>
    </div>
  );
}

export function EnterprisePage() {
  const snack = useSnack();
  const [form, setForm] = useState<any>(null);
  const [cert, setCert] = useState<{ installed: boolean; generating?: boolean }>({ installed: false });
  const load = async () => {
    try { setForm(await get("/api/pineap/enterprise/settings")); } catch { /* ignore */ }
    try { setCert(await get("/api/pineap/enterprise/cert")); } catch { /* ignore */ }
  };
  useEffect(() => { load(); }, []);
  useInterval(() => { if (cert.generating) load(); }, 2500);
  if (!form) return <div className="page"><PageTabs items={tabs} /><Empty>Loading…</Empty></div>;
  const ch = (k: string, v: any) => setForm({ ...form, [k]: v });
  const save = async () => {
    try { await put("/api/pineap/enterprise/settings", form); snack("Enterprise Settings Saved"); }
    catch (e: any) { snack(e.message, true); }
  };
  const gen = async () => {
    try { await post("/api/pineap/enterprise/generatecert", {}); snack("Generating certificate…"); setTimeout(load, 1500); }
    catch (e: any) { snack(e.message, true); }
  };
  const removeCert = async () => {
    try { await del("/api/pineap/enterprise/cert"); snack("Removed Enterprise Certificate"); load(); }
    catch (e: any) { snack(e.message, true); }
  };
  return (
    <div className="page">
      <PageTabs items={tabs} />
      <Card title="Evil Enterprise Access Point">
        <div className="grid grid-2">
          <Field label="SSID" value={form.ssid || ""} onChange={(v) => ch("ssid", v)} />
          <Field label="BSSID" value={form.bssid || ""} onChange={(v) => ch("bssid", v)} />
          <Field label="Type" value={form.type || "wpa2+ccmp"} onChange={(v) => ch("type", v)}
            options={[{ value: "wpa2+ccmp", label: "WPA2 Enterprise" }, { value: "wpa+ccmp", label: "WPA Enterprise" }]} />
          <Field label="Downgrade" value={form.downgrade || "DISABLED"} onChange={(v) => ch("downgrade", v)}
            options={[{ value: "DISABLED", label: "Disabled" }, { value: "ENABLED", label: "Enabled" }]} />
        </div>
        <div className="stack">
          <Toggle checked={!!form.enabled} onChange={(v) => ch("enabled", v)} label="Enabled" />
          <Toggle checked={!!form.associations} onChange={(v) => ch("associations", v)} label="Allow associations" />
          <div className="row between">
            <span>{cert.installed ? "Certificate installed" : cert.generating ? "Generating certificate…" : "No certificate installed"}</span>
            {cert.installed
              ? <button className="btn btn-danger" onClick={removeCert}>Remove Certificate</button>
              : <button className="btn btn-primary" onClick={gen}>Generate Certificate</button>}
          </div>
        </div>
        <div className="row end"><button className="btn btn-primary" onClick={save}>Save</button></div>
      </Card>
    </div>
  );
}

export function ImpersonationPage() {
  const snack = useSnack();
  const [pool, setPool] = useState("");
  const [s, setS] = useState<PineApSettings | null>(null);
  useEffect(() => {
    (async () => {
      try {
        const r = await get<{ ssids: string }>("/api/pineap/ssids");
        setPool(r.ssids || "");
      } catch { /* ignore */ }
      try { setS(await get<PineApSettings>("/api/pineap/settings")); } catch { /* ignore */ }
    })();
  }, []);
  const savePool = async () => {
    try {
      await del("/api/pineap/ssids");
      for (const ssid of pool.split("\n").map((x) => x.trim()).filter(Boolean)) {
        await put("/api/pineap/ssids/ssid", { ssid: b64encode(ssid) });
      }
      snack("SSID pool saved");
    } catch (e: any) { snack(e.message, true); }
  };
  const toggle = async (key: string, v: boolean) => {
    if (!s) return;
    const next = { ...s, settings: { ...s.settings, [key]: v } };
    setS(next);
    try { await put("/api/pineap/settings", { mode: s.mode, settings: next.settings }); }
    catch (e: any) { snack(e.message, true); }
  };
  return (
    <div className="page">
      <PageTabs items={tabs} />
      <div className="grid grid-2">
        <Card title="SSID Pool">
          <div className="card-intro">SSIDs advertised by PineAP and used for impersonation. One per line.</div>
          <Field label="SSIDs" value={pool} onChange={setPool} textarea />
          <div className="row end"><button className="btn btn-primary" onClick={savePool}>Save SSID Pool</button></div>
        </Card>
        <Card title="Impersonation Settings">
          {s && (
            <div className="stack">
              <Toggle checked={s.settings.broadcast_ssid_pool} onChange={(v) => toggle("broadcast_ssid_pool", v)} label="Broadcast SSID Pool" />
              <Toggle checked={s.settings.broadcast_ssid_pool_random} onChange={(v) => toggle("broadcast_ssid_pool_random", v)} label="Randomize broadcast SSIDs" />
              <Toggle checked={s.settings.capture_ssids} onChange={(v) => toggle("capture_ssids", v)} label="Capture SSIDs from probe requests" />
              <Toggle checked={s.settings.karma} onChange={(v) => toggle("karma", v)} label="Karma (respond to all probes)" />
              <div className="muted small">The pool currently contains {pool.split("\n").filter(Boolean).length} SSIDs.</div>
            </div>
          )}
        </Card>
      </div>
    </div>
  );
}

export function PineApClientsPage() {
  const snack = useSnack();
  const [clients, setClients] = useState<any[]>([]);
  const [previous, setPrevious] = useState<any[]>([]);
  const load = async () => {
    try { const r = await get<any[] | null>("/api/pineap/clients"); setClients(Array.isArray(r) ? r : []); } catch { /* ignore */ }
    try { const r = await get<any[] | null>("/api/pineap/previousclients"); setPrevious(Array.isArray(r) ? r : []); } catch { /* ignore */ }
  };
  useEffect(() => { load(); }, []);
  useInterval(load, 5000);
  const kick = async (mac: string) => {
    try { await del("/api/pineap/clients/kick", { mac }); snack(`Kicked ${mac}`); load(); }
    catch (e: any) { snack(e.message, true); }
  };
  const removePrev = async (mac: string) => {
    try { await del("/api/pineap/previousclients/remove", { mac }); load(); }
    catch (e: any) { snack(e.message, true); }
  };
  return (
    <div className="page">
      <PageTabs items={tabs} />
      <SummaryCards ssids={0} clients={clients.length} handshakes={0} />
      <Card title="Clients">
        <div className="table-wrap">
          <table className="mat">
            <thead><tr><th>MAC</th><th>SSID</th><th>BSSID</th><th>Signal</th><th>Status</th><th></th></tr></thead>
            <tbody>
              {clients.length === 0 ? <tr className="empty-row"><td colSpan={6}>No clients</td></tr> : clients.map((c) => (
                <tr key={c.client_mac}>
                  <td className="monospace">{c.client_mac}</td>
                  <td>{c.client_ssid || "—"}</td>
                  <td className="monospace">{c.client_bssid || "—"}</td>
                  <td>{c.signal ?? ""}</td>
                  <td>{c.associated ? <span className="pill green">Associated</span> : <span className="pill">Probe</span>}</td>
                  <td className="right"><button className="btn btn-small btn-danger" onClick={() => kick(c.client_mac)}>Kick</button></td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </Card>
      <Card title="Previous Clients">
        <div className="table-wrap">
          <table className="mat">
            <thead><tr><th>MAC</th><th>SSID</th><th></th></tr></thead>
            <tbody>
              {previous.length === 0 ? <tr className="empty-row"><td colSpan={3}>No previous clients</td></tr> : previous.map((c) => (
                <tr key={c.mac}>
                  <td className="monospace">{c.mac}</td>
                  <td>{c.ssid || "—"}</td>
                  <td className="right"><button className="icon-button" onClick={() => removePrev(c.mac)}><Icon name="delete" /></button></td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </Card>
    </div>
  );
}

export function FilteringPage() {
  const snack = useSnack();
  const [clientMode, setClientMode] = useState("deny");
  const [ssidMode, setSsidMode] = useState("deny");
  const [clientList, setClientList] = useState("");
  const [ssidList, setSsidList] = useState("");
  const [s, setS] = useState<PineApSettings | null>(null);
  useEffect(() => {
    (async () => {
      try { setClientMode((await get<{ mode: string }>("/api/pineap/filters/client/mode")).mode); } catch { /* ignore */ }
      try { setSsidMode((await get<{ mode: string }>("/api/pineap/filters/ssid/mode")).mode); } catch { /* ignore */ }
      try { setClientList(await get<string>("/api/pineap/filters/client/list")); } catch { /* ignore */ }
      try { setSsidList(await get<string>("/api/pineap/filters/ssid/list")); } catch { /* ignore */ }
      try { setS(await get<PineApSettings>("/api/pineap/settings")); } catch { /* ignore */ }
    })();
  }, []);
  const saveClientMode = async (mode: string) => {
    setClientMode(mode);
    try { await put("/api/pineap/filters/client/mode", { mode }); snack("Saved Client Filter Mode"); }
    catch (e: any) { snack(e.message, true); }
  };
  const saveSsidMode = async (mode: string) => {
    setSsidMode(mode);
    try { await put("/api/pineap/filters/ssid/mode", { mode }); snack("Saved SSID Filter Mode"); }
    catch (e: any) { snack(e.message, true); }
  };
  const saveClientList = async () => {
    try {
      await del("/api/pineap/filters/client/list", { mac: "" });
      for (const mac of clientList.split("\n").map((x) => x.trim()).filter(Boolean))
        await put("/api/pineap/filters/client/list", { mac });
      snack("Client filter saved");
    } catch (e: any) { snack(e.message, true); }
  };
  const saveSsidList = async () => {
    try {
      await del("/api/pineap/filters/ssid/list", { ssid: "" });
      for (const ssid of ssidList.split("\n").map((x) => x.trim()).filter(Boolean))
        await put("/api/pineap/filters/ssid/list", { ssid });
      snack("SSID filter saved");
    } catch (e: any) { snack(e.message, true); }
  };
  const toggleAuto = async (key: string, v: boolean) => {
    if (!s) return;
    const next = { ...s, settings: { ...s.settings, [key]: v } };
    setS(next);
    try { await put("/api/pineap/settings", { mode: s.mode, settings: next.settings }); } catch { /* ignore */ }
  };
  return (
    <div className="page">
      <PageTabs items={tabs} />
      <div className="grid grid-2">
        <Card title="Client Filtering">
          <Field label="Mode" value={clientMode} onChange={saveClientMode}
            options={[{ value: "deny", label: "Deny listed clients" }, { value: "allow", label: "Allow only listed clients" }]} />
          <Field label="Client MAC Addresses" value={clientList} onChange={setClientList} textarea />
          <div className="row between">
            {s && <Toggle checked={s.settings.connect_notifications} onChange={(v) => toggleAuto("connect_notifications", v)} label="Auto add clients" />}
            <button className="btn btn-primary" onClick={saveClientList}>Save</button>
          </div>
        </Card>
        <Card title="SSID Filtering">
          <Field label="Mode" value={ssidMode} onChange={saveSsidMode}
            options={[{ value: "deny", label: "Deny listed SSIDs" }, { value: "allow", label: "Allow only listed SSIDs" }]} />
          <Field label="SSIDs" value={ssidList} onChange={setSsidList} textarea />
          <div className="row between">
            {s && <Toggle checked={s.settings.capture_ssids} onChange={(v) => toggleAuto("capture_ssids", v)} label="Auto capture SSIDs" />}
            <button className="btn btn-primary" onClick={saveSsidList}>Save</button>
          </div>
        </Card>
      </div>
    </div>
  );
}
