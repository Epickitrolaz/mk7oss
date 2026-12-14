import { useEffect, useMemo, useState } from "react";
import { del, get, post, put, b64encode } from "../api";
import { useTheme } from "../theme";
import {
  BarChart, Card, Dialog, DoughnutChart, Empty, Field, Icon, InnerTabs, Paginator,
  Toggle, useInterval, useSnack,
} from "../components";

type ScanStatus = {
  captureRunning: boolean; scanRunning: boolean; continuous: boolean;
  scanPercent: number; scanID: number; scanDuration: number; band: number; autoHandshake: boolean;
};
type Scan = { scan_id: number; date: string };
type Summary = {
  numAps: number; numClients: number; numAssociatedClients: number; numUnassociatedClients: number;
  channels: Record<string, number>; encryption: Record<string, number>;
};
type AP = {
  scan_id: number; ssid: string; bssid: string; encryption: number; hidden: number;
  channel: number; signal: number; wps: number; mfp: number; first_seen: number; last_seen: number; probes: number;
  clients?: any[];
};
type Client = {
  scan_id: number; mac: string; client_mac: string; bssid: string; ssid: string;
  first_seen: number; last_seen: number; broadcast_probes: number; direct_probes: number;
};
type Handshake = {
  mac: string; client: string; bssid: string; type: string; part_mask: number;
  extension: string; filename: string; location: string; size: number;
};

function securityName(mask: number) {
  mask = Number(mask) || 0;
  if (mask === 0) return "Open";
  if (mask === 2) return "WEP";
  let s = "";
  if (mask & 16) s += "WPA3 ";
  if (mask & 8) s += "WPA2 ";
  if (mask & 4) s += "WPA ";
  if (!s) s = "WEP ";
  return s + ((mask & Math.pow(2, 33)) ? "(Enterprise)" : "(PSK)");
}

export function ReconPage({ tab: initialTab = "scanning" }: { tab?: "scanning" | "handshakes" }) {
  const snack = useSnack();
  const { theme } = useTheme();
  const [tab, setTab] = useState<"scanning" | "handshakes">(initialTab);
  useEffect(() => { setTab(initialTab); }, [initialTab]);
  const [status, setStatus] = useState<ScanStatus | null>(null);
  const [scans, setScans] = useState<Scan[]>([]);
  const [selected, setSelected] = useState<number | null>(null);
  const [summary, setSummary] = useState<Summary | null>(null);
  const [view, setView] = useState<"ap" | "client">("ap");
  const [aps, setAps] = useState<AP[]>([]);
  const [clients, setClients] = useState<Client[]>([]);
  const [total, setTotal] = useState(0);
  const [page, setPage] = useState(0);
  const [pageSize, setPageSize] = useState(10);
  const [search, setSearch] = useState("");
  const [sortCol, setSortCol] = useState("last_seen");
  const [sortDir, setSortDir] = useState("desc");
  const [showSettings, setShowSettings] = useState(false);
  const [duration, setDuration] = useState(30);
  const [band, setBand] = useState("2");
  const [autoHandshake, setAutoHandshake] = useState(false);
  const [detail, setDetail] = useState<{ kind: "ap"; row: AP } | { kind: "client"; row: Client } | null>(null);
  const [handshakes, setHandshakes] = useState<Handshake[]>([]);
  const [hsRunning, setHsRunning] = useState(false);
  const [hsBssid, setHsBssid] = useState("");
  const [showStartHs, setShowStartHs] = useState(false);
  const [hsTarget, setHsTarget] = useState({ bssid: "", ssid: "", channel: "" });

  const loadStatus = async () => {
    try { setStatus(await get<ScanStatus>("/api/recon/status")); } catch { /* ignore */ }
  };
  const loadScans = async () => {
    try {
      const r = await get<Scan[] | null>("/api/recon/scans");
      const list = Array.isArray(r) ? r : [];
      setScans(list);
      if (list.length && (selected === null || !list.find((s) => s.scan_id === selected))) {
        setSelected(list[list.length - 1].scan_id);
      }
      if (!list.length) { setSelected(null); setSummary(null); setAps([]); setClients([]); }
    } catch { /* ignore */ }
  };
  const loadHandshakes = async () => {
    try {
      const r = await get<{ handshakes: Handshake[] | null }>("/api/pineap/handshakes");
      setHandshakes(Array.isArray(r.handshakes) ? r.handshakes : []);
      const c = await get<{ captureRunning: boolean; bssid: string }>("/api/pineap/handshakes/check");
      setHsRunning(!!c.captureRunning); setHsBssid(c.bssid || "");
    } catch { /* ignore */ }
  };
  const loadSummary = async (id: number | null) => {
    if (id === null) return;
    try { setSummary(await get<Summary>(`/api/recon/scans/${id}/summary`)); } catch { setSummary(null); }
  };
  const loadRows = async (id: number | null) => {
    if (id === null) { setAps([]); setClients([]); setTotal(0); return; }
    try {
      const body = { search, page, pageSize, sortCol, sortDir };
      if (view === "ap") {
        const r = await post<{ totalLength: number; aps: AP[] }>(`/api/recon/scans/${id}/ap`, body);
        setAps(r.aps || []); setTotal(r.totalLength || 0);
      } else {
        const r = await post<{ totalLength: number; clients: Client[] }>(`/api/recon/scans/${id}/client`, body);
        setClients(r.clients || []); setTotal(r.totalLength || 0);
      }
    } catch { /* ignore */ }
  };

  useEffect(() => {
    document.title = "WiFi Pineapple";
    loadStatus(); loadScans(); loadHandshakes();
  }, []);
  useEffect(() => { loadSummary(selected); }, [selected]);
  useEffect(() => { setPage(0); }, [view, search, selected]);
  useEffect(() => { loadRows(selected); }, [selected, view, page, pageSize, search, sortCol, sortDir]);
  useInterval(async () => {
    await loadStatus();
    if (!status?.scanRunning) { /* still refresh lists occasionally */ }
    await loadHandshakes();
  }, 4000);
  useInterval(() => { if (status?.scanRunning) loadScans(); }, 5000);

  const startScan = async () => {
    try {
      await post("/api/recon/start", { live: false, autoHandshake, scan_time: duration, continuous: duration === 0, band });
      snack("Started Recon Scan");
      await loadStatus();
      setTimeout(loadScans, 800);
    } catch (e: any) { snack(e.message, true); }
  };
  const stopScan = async () => {
    try { await post("/api/recon/stop", {}); snack("Stopped Recon Scan"); await loadStatus(); await loadScans(); }
    catch (e: any) { snack(e.message, true); }
  };
  const deleteScan = async () => {
    if (selected === null || !window.confirm(`Delete scan #${selected}?`)) return;
    try { await del(`/api/recon/scans/${selected}`); snack("Scan Deleted"); setSelected(null); await loadScans(); }
    catch (e: any) { snack(e.message, true); }
  };
  const downloadScan = () => {
    if (selected === null) return;
    post<any>(`/api/recon/scans/${selected}/download/json`, null)
      .then((data) => {
        const blob = new Blob([JSON.stringify(data, null, 2)], { type: "application/json" });
        const a = document.createElement("a");
        a.href = URL.createObjectURL(blob);
        a.download = `recon-scan-${selected}.json`;
        a.click();
        URL.revokeObjectURL(a.href);
      })
      .catch((e) => snack(e.message, true));
  };
  const addSsidPool = async (ssid: string) => {
    try { await put("/api/pineap/ssids/ssid", { ssid: b64encode(ssid) }); snack("Added SSID to Pool"); }
    catch (e: any) { snack(e.message, true); }
  };
  const addSsidFilter = async (ssid: string) => {
    try { await put("/api/pineap/filters/ssid/list", { ssid }); snack("Added SSID to Filter"); }
    catch (e: any) { snack(e.message, true); }
  };
  const addMacFilter = async (mac: string) => {
    try { await put("/api/pineap/filters/client/list", { mac }); snack("Added Client to Filter"); }
    catch (e: any) { snack(e.message, true); }
  };
  const deauthAp = async (ap: AP) => {
    try {
      const cl = (ap.clients || []).map((c) => c.client_mac || c.mac);
      await post("/api/pineap/deauth/ap", {
        bssid: ap.bssid, channel: ap.channel, multiplier: 5,
        clients: cl.length ? cl : ["FF:FF:FF:FF:FF:FF"],
      });
      snack("Deauthing AP");
    } catch (e: any) { snack(e.message, true); }
  };
  const deauthClient = async (c: Client) => {
    try {
      await post("/api/pineap/deauth/client", { bssid: c.bssid, mac: c.mac || c.client_mac, channel: 0, multiplier: 5 });
      snack("Deauthing Client");
    } catch (e: any) { snack(e.message, true); }
  };
  const startHandshake = async () => {
    try {
      await post("/api/pineap/handshakes/start", {
        bssid: hsTarget.bssid, ssid: hsTarget.ssid, channel: Number(hsTarget.channel) || 0,
      });
      snack("Started Handshake Capture");
      setShowStartHs(false);
      await loadHandshakes();
    } catch (e: any) { snack(e.message, true); }
  };
  const stopHandshake = async () => {
    try { await post("/api/pineap/handshakes/stop", {}); snack("Stopped Handshake Capture"); await loadHandshakes(); }
    catch (e: any) { snack(e.message, true); }
  };
  const deleteHandshake = async (h: Handshake) => {
    try { await del("/api/pineap/handshakes/delete", { filename: h.filename }); snack("Handshake deleted"); await loadHandshakes(); }
    catch (e: any) { snack(e.message, true); }
  };

  const encEntries = summary ? Object.entries(summary.encryption) : [];
  const encNames: Record<string, string> = { "0": "Open", "2": "WEP", "4": "WPA", "8": "WPA2", "16": "WPA3" };
  const channelEntries = summary ? Object.entries(summary.channels) : [];

  const sortHeader = (col: string) => {
    if (sortCol === col) setSortDir(sortDir === "asc" ? "desc" : "asc");
    else { setSortCol(col); setSortDir("asc"); }
  };
  const sortIcon = (col: string) => sortCol === col ? (sortDir === "asc" ? "arrow_upward" : "arrow_downward") : "";

  return (
    <div className="page">
      <div className="page-tabs">
        <button className={"page-tab" + (tab === "scanning" ? " active" : "")} onClick={() => setTab("scanning")}>
          <Icon name="settings_input_antenna" /> Scanning
        </button>
        <button className={"page-tab" + (tab === "handshakes" ? " active" : "")} onClick={() => setTab("handshakes")}>
          <Icon name="vpn_key" /> Handshakes
        </button>
      </div>

      {tab === "scanning" ? (
        <>
          <div className="grid grid-4">
            <Card title="Wireless Landscape">
              {!summary || summary.numAps + summary.numClients === 0 ? (
                <div className="empty" style={{ padding: "30px 8px" }}>No wireless landscape data is available yet.</div>
              ) : (
                <>
                  <div style={{ height: 150 }}><DoughnutChart key={theme} labels={["APs", "Clients", "Unassociated"]}
                    values={[summary.numAps, summary.numAssociatedClients, summary.numUnassociatedClients]}
                    colors={["#43a047", "#1e88e5", "#8e24aa"]} /></div>
                  <div className="chart-legend">
                    <span className="legend-item"><i className="legend-swatch" style={{ background: "#43a047" }} />APs</span>
                    <span className="legend-item"><i className="legend-swatch" style={{ background: "#1e88e5" }} />Clients</span>
                  </div>
                </>
              )}
            </Card>
            <Card title="Channel Distribution">
              {channelEntries.length === 0 ? <div className="empty" style={{ padding: "30px 8px" }}>No channel distribution data is available yet.</div> : (
                <div style={{ height: 190 }}><BarChart key={theme} labels={channelEntries.map(([c]) => c)} values={channelEntries.map(([, n]) => n)} /></div>
              )}
            </Card>
            <Card title="Handshakes">
              <div className="center stack" style={{ paddingTop: 6 }}>
                <div style={{ fontSize: 36 }}>{handshakes.length}</div>
                <div className="muted small">Handshakes Captured</div>
                <Toggle checked={autoHandshake} onChange={setAutoHandshake} label="Automatically Collect Any Handshakes" />
              </div>
            </Card>
            <Card title="Previous Scans">
              {scans.length === 0 ? <div className="empty" style={{ padding: "18px 0" }}>No scans</div> : (
                <div className="stack">
                  <Field label="Previous Scan" value={String(selected ?? "")} onChange={(v) => setSelected(Number(v))}
                    options={scans.map((s) => ({ value: String(s.scan_id), label: `${s.date.replace("T", " ").replace("Z", "")}` }))} />
                  <div className="row">
                    <button className="icon-button" onClick={downloadScan} title="Download JSON"><Icon name="file_download" /></button>
                    <button className="icon-button" onClick={deleteScan} title="Delete scan"><Icon name="delete" /></button>
                  </div>
                </div>
              )}
            </Card>
          </div>

          <div className="card row wrap" style={{ gap: 12 }}>
            <Field label="Scan Duration" value={String(duration)} onChange={(v) => setDuration(Number(v))}
              options={[
                { value: "30", label: "30 Seconds" }, { value: "60", label: "1 Minute" },
                { value: "120", label: "2 Minutes" }, { value: "300", label: "5 Minutes" },
                { value: "600", label: "10 Minutes" }, { value: "0", label: "Continuous" },
              ]} />
            <div className="segmented" style={{ alignSelf: "center" }}>
              {[["2", "Both"], ["0", "2.4 GHz"], ["1", "5 GHz"]].map(([v, l]) => (
                <button key={v} className={band === v ? "active" : ""} onClick={() => setBand(v)}>{l}</button>
              ))}
            </div>
            <div className="grow" />
            <button className="icon-button" onClick={() => setShowSettings(true)} title="Scan settings"><Icon name="settings" /></button>
            {status?.scanRunning ? (
              <button className="btn btn-primary" onClick={stopScan}>Stop Scan</button>
            ) : (
              <button className="btn btn-primary" onClick={startScan}>Start Scan</button>
            )}
          </div>
          {status?.scanRunning && (
            <div className="card" style={{ padding: 12 }}>
              <div className="row between small">
                <span>{status.continuous ? "Scanning continuously…" : "Scanning…"}</span>
                <span>{status.scanPercent}%{status.continuous ? " of pass" : ""}</span>
              </div>
              <div className="progress" style={{ marginTop: 6 }}><i style={{ width: `${status.scanPercent}%` }} /></div>
            </div>
          )}

          <Card>
            <div className="row between" style={{ marginBottom: 8 }}>
              <div className="tabs" style={{ margin: 0, border: 0 }}>
                <button className={"tab" + (view === "ap" ? " active" : "")} onClick={() => setView("ap")}>APs <Icon name="help_outline" style={{ fontSize: 16, marginLeft: 4 }} /></button>
                <button className={"tab" + (view === "client" ? " active" : "")} onClick={() => setView("client")}>Clients <Icon name="help_outline" style={{ fontSize: 16, marginLeft: 4 }} /></button>
              </div>
              <div className="row">
                <Field label="Search" value={search} onChange={setSearch} />
                <div className="segmented">
                  <button className="active"><Icon name="view_list" /></button>
                  <button><Icon name="dashboard" /></button>
                </div>
              </div>
            </div>

            <div className="table-wrap">
              {view === "ap" ? (
                <table className="mat">
                  <thead>
                    <tr>
                      <th onClick={() => sortHeader("ssid")}>SSID <Icon name={sortIcon("ssid")} style={{ fontSize: 14 }} /></th>
                      <th onClick={() => sortHeader("bssid")}>BSSID <Icon name={sortIcon("bssid")} style={{ fontSize: 14 }} /></th>
                      <th onClick={() => sortHeader("clients")}>Clients</th>
                      <th>Security</th>
                      <th onClick={() => sortHeader("mfp")}>MFP</th>
                      <th onClick={() => sortHeader("wps")}>WPS</th>
                      <th onClick={() => sortHeader("channel")}>Channel <Icon name={sortIcon("channel")} style={{ fontSize: 14 }} /></th>
                      <th onClick={() => sortHeader("signal")}>Signal <Icon name={sortIcon("signal")} style={{ fontSize: 14 }} /></th>
                      <th onClick={() => sortHeader("last_seen")}>Last Seen <Icon name={sortIcon("last_seen")} style={{ fontSize: 14 }} /></th>
                    </tr>
                  </thead>
                  <tbody>
                    {aps.length === 0 ? <tr className="empty-row"><td colSpan={9}>No access points</td></tr> : aps.map((a) => (
                      <tr key={a.bssid} className="clickable" onClick={() => setDetail({ kind: "ap", row: a })}>
                        <td>{a.ssid || <span className="muted">(hidden)</span>}</td>
                        <td className="monospace">{a.bssid}</td>
                        <td>{a.clients?.length || 0}</td>
                        <td>{securityName(a.encryption)}</td>
                        <td>{a.mfp ? "Yes" : ""}</td>
                        <td>{a.wps ? "Yes" : ""}</td>
                        <td>{a.channel}</td>
                        <td>{a.signal}</td>
                        <td>{new Date(a.last_seen * 1000).toLocaleString()}</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              ) : (
                <table className="mat">
                  <thead><tr>
                    <th onClick={() => sortHeader("mac")}>MAC <Icon name={sortIcon("mac")} style={{ fontSize: 14 }} /></th>
                    <th>SSID</th><th>BSSID</th><th>Probes</th><th>Last Seen</th>
                  </tr></thead>
                  <tbody>
                    {clients.length === 0 ? <tr className="empty-row"><td colSpan={5}>No clients</td></tr> : clients.map((c) => (
                      <tr key={c.mac} className="clickable" onClick={() => setDetail({ kind: "client", row: c })}>
                        <td className="monospace">{c.mac}</td>
                        <td>{c.ssid || "—"}</td>
                        <td className="monospace">{c.bssid || "—"}</td>
                        <td>{c.broadcast_probes + c.direct_probes}</td>
                        <td>{new Date(c.last_seen * 1000).toLocaleString()}</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              )}
            </div>
            <Paginator page={page} pageSize={pageSize} total={total} onPage={setPage} onPageSize={setPageSize} />
          </Card>
        </>
      ) : (
        <Card title="Handshakes" actions={
          hsRunning ? <button className="btn btn-primary" onClick={stopHandshake}>Stop Capture {hsBssid && `(${hsBssid})`}</button>
            : <button className="btn btn-primary" onClick={() => { setHsTarget({ bssid: "", ssid: "", channel: "" }); setShowStartHs(true); }}>Start Capture</button>
        }>
          <div className="table-wrap">
            <table className="mat">
              <thead><tr><th>BSSID</th><th>Client</th><th>Type</th><th>M1</th><th>M2</th><th>M3</th><th>M4</th><th>Format</th><th></th></tr></thead>
              <tbody>
                {handshakes.length === 0 ? <tr className="empty-row"><td colSpan={9}>No handshakes captured</td></tr> : handshakes.map((h) => (
                  <tr key={h.filename}>
                    <td className="monospace">{h.bssid}</td>
                    <td className="monospace">{h.client || "—"}</td>
                    <td>{h.type}</td>
                    <td>{h.part_mask & 1 ? "✓" : ""}</td>
                    <td>{h.part_mask & 2 ? "✓" : ""}</td>
                    <td>{h.part_mask & 4 ? "✓" : ""}</td>
                    <td>{h.part_mask & 8 ? "✓" : ""}</td>
                    <td>{h.extension.toUpperCase()}</td>
                    <td className="right">
                      <a className="icon-button" href={h.location} download><Icon name="file_download" /></a>
                      <button className="icon-button" onClick={() => deleteHandshake(h)}><Icon name="delete" /></button>
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        </Card>
      )}

      {showSettings && (
        <Dialog title="Scan Settings" onClose={() => setShowSettings(false)}
          actions={<>
            <button className="btn" onClick={() => setShowSettings(false)}>Cancel</button>
            <button className="btn btn-primary" onClick={() => { setShowSettings(false); snack("Scan settings saved"); }}>Save</button>
          </>}>
          <Field label="Scan Duration" value={String(duration)} onChange={(v) => setDuration(Number(v))}
            options={[{ value: "30", label: "30 Seconds" }, { value: "60", label: "1 Minute" }, { value: "300", label: "5 Minutes" }, { value: "0", label: "Continuous" }]} />
          <Field label="Band" value={band} onChange={setBand}
            options={[{ value: "2", label: "2.4 + 5 GHz" }, { value: "0", label: "2.4 GHz" }, { value: "1", label: "5 GHz" }]} />
          <Toggle checked={autoHandshake} onChange={setAutoHandshake} label="Automatically collect handshakes" />
        </Dialog>
      )}

      {detail && (
        <Dialog title={detail.kind === "ap" ? (detail.row.ssid || "(hidden)") : detail.row.mac}
          subtitle={detail.kind === "ap" ? detail.row.bssid : (detail.row.bssid || "Client")}
          onClose={() => setDetail(null)}
          actions={<button className="btn" onClick={() => setDetail(null)}>Close</button>}>
          {detail.kind === "ap" ? (
            <>
              <div className="kv">
                <span className="k">Security</span><span>{securityName(detail.row.encryption)}</span>
                <span className="k">Channel</span><span>{detail.row.channel}</span>
                <span className="k">Signal</span><span>{detail.row.signal} dBm</span>
                <span className="k">Clients</span><span>{detail.row.clients?.length || 0}</span>
                <span className="k">Probes</span><span>{detail.row.probes}</span>
                <span className="k">WPS</span><span>{detail.row.wps ? "Yes" : "No"}</span>
                <span className="k">MFP</span><span>{detail.row.mfp ? "Yes" : "No"}</span>
              </div>
              <div className="action-grid">
                <button className="btn btn-outline" onClick={() => addSsidPool(detail.row.ssid)}>
                  <Icon name="add" /> Add SSID to PineAP Pool
                </button>
                <button className="btn btn-outline" onClick={() => addSsidFilter(detail.row.ssid)}>
                  <Icon name="filter_list" /> Add SSID to Filter
                </button>
                <button className="btn btn-outline" onClick={() => { setHsTarget({ bssid: detail.row.bssid, ssid: detail.row.ssid, channel: String(detail.row.channel) }); setShowStartHs(true); setDetail(null); }}>
                  <Icon name="vpn_key" /> Capture Handshake
                </button>
                <button className="btn btn-outline btn-danger" onClick={() => deauthAp(detail.row)}>
                  <Icon name="close" /> Deauth AP
                </button>
              </div>
            </>
          ) : (
            <>
              <div className="kv">
                <span className="k">SSID</span><span>{detail.row.ssid || "—"}</span>
                <span className="k">BSSID</span><span className="monospace">{detail.row.bssid || "—"}</span>
                <span className="k">Broadcast probes</span><span>{detail.row.broadcast_probes}</span>
                <span className="k">Direct probes</span><span>{detail.row.direct_probes}</span>
              </div>
              <div className="action-grid">
                <button className="btn btn-outline" onClick={() => addMacFilter(detail.row.mac)}>
                  <Icon name="filter_list" /> Add Client to Filter
                </button>
                <button className="btn btn-outline btn-danger" onClick={() => deauthClient(detail.row)}>
                  <Icon name="close" /> Deauth Client
                </button>
              </div>
            </>
          )}
        </Dialog>
      )}

      {showStartHs && (
        <Dialog title="Start Handshake Capture" onClose={() => setShowStartHs(false)}
          actions={<>
            <button className="btn" onClick={() => setShowStartHs(false)}>Cancel</button>
            <button className="btn btn-primary" onClick={startHandshake}>Start</button>
          </>}>
          <Field label="BSSID" value={hsTarget.bssid} onChange={(v) => setHsTarget({ ...hsTarget, bssid: v })} />
          <Field label="SSID" value={hsTarget.ssid} onChange={(v) => setHsTarget({ ...hsTarget, ssid: v })} />
          <Field label="Channel" value={hsTarget.channel} onChange={(v) => setHsTarget({ ...hsTarget, channel: v })} />
        </Dialog>
      )}
    </div>
  );
}
