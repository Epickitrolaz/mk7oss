import { useEffect, useState } from "react";
import { Link } from "react-router-dom";
import { del, get } from "../api";
import { useTheme } from "../theme";
import { Card, DoughnutChart, BarChart, Empty, Icon, useInterval, timeAgo, useSnack } from "../components";

type Cards = {
  systemStatus: { cpuUsage: string; memoryUsage: string; temperature: string };
  diskUsage: { rootUsage: string };
  clientsConnected: string;
  previousClients: string;
  ssidsSeen: { totalSSIDs: string; currentSSIDs: string };
  reconScansRan: number;
};
type Client = { client_mac: string; client_ssid?: string; client_bssid?: string; signal?: number; associated?: boolean };
type Notification = { id: number; message: string; level: number; module_name?: string; module?: string; timestamp?: number };
type Summary = {
  numAps: number; numClients: number; numAssociatedClients: number;
  numUnassociatedClients: number; channels: Record<string, number>; encryption: Record<string, number>;
};

export function DashboardPage() {
  const [cards, setCards] = useState<Cards | null>(null);
  const [clients, setClients] = useState<Client[]>([]);
  const [notifications, setNotifications] = useState<Notification[]>([]);
  const [campaigns, setCampaigns] = useState<any[]>([]);
  const [summary, setSummary] = useState<Summary | null>(null);
  const snack = useSnack();
  const { theme } = useTheme();

  const loadCards = async () => {
    try { setCards(await get<Cards>("/api/dashboard/cards")); } catch { /* ignore */ }
  };
  const loadClients = async () => {
    try {
      const r = await get<Client[] | null>("/api/pineap/clients");
      setClients(Array.isArray(r) ? r : []);
    } catch { /* ignore */ }
  };
  const loadNotifications = async () => {
    try {
      const r = await get<Notification[]>("/api/notifications");
      setNotifications(Array.isArray(r) ? r : []);
    } catch { /* ignore */ }
  };
  const loadCampaigns = async () => {
    try {
      const r = await get<{ campaigns: any[] | null }>("/api/campaigns");
      setCampaigns(Array.isArray(r.campaigns) ? r.campaigns : []);
    } catch { /* ignore */ }
  };
  const loadSummary = async () => {
    try {
      const scans = await get<{ scan_id: number }[] | null>("/api/recon/scans");
      if (!Array.isArray(scans) || scans.length === 0) { setSummary(null); return; }
      const id = scans[scans.length - 1].scan_id;
      const s = await get<Summary>(`/api/recon/scans/${id}/summary`);
      setSummary(s);
    } catch { /* ignore */ }
  };

  useEffect(() => {
    document.title = "WiFi Pineapple";
    loadCards(); loadClients(); loadNotifications(); loadCampaigns(); loadSummary();
  }, []);
  useInterval(() => { loadCards(); loadClients(); loadNotifications(); loadCampaigns(); }, 6000);

  const clearNotifications = async () => {
    try { await del("/api/notifications"); } catch { /* ignore */ }
    setNotifications([]);
  };
  const removeNotification = async (id: number) => {
    try { await del(`/api/notifications/${id}`); } catch { /* ignore */ }
    setNotifications((n) => n.filter((x) => x.id !== id));
  };

  const encNames: Record<string, string> = { "0": "Open", "2": "WEP", "4": "WPA", "8": "WPA2", "16": "WPA3" };
  const encEntries = summary ? Object.entries(summary.encryption) : [];
  const encLabels = encEntries.map(([k]) => encNames[k] || `0x${k}`);
  const encValues = encEntries.map(([, v]) => v);
  const colors = ["#43a047", "#1e88e5", "#8e24aa", "#e53935", "#fb8c00"];

  return (
    <div className="page">
      <div className="grid grid-4">
        <div className="card metric-card">
          <div className="metric-title">System Status</div>
          <div className="metric-row">
            <div className="metric"><span className="metric-value">{cards?.systemStatus?.cpuUsage || "0%"}</span><span className="metric-label">CPU</span></div>
            <div className="metric"><span className="metric-value">{cards?.systemStatus?.memoryUsage || "0%"}</span><span className="metric-label">MEM</span></div>
          </div>
        </div>
        <div className="card metric-card">
          <div className="metric-title">Disk Usage</div>
          <div className="metric-row">
            <div className="metric"><span className="metric-value">{cards?.diskUsage?.rootUsage || "0%"}</span><span className="metric-label">ROOT</span></div>
          </div>
        </div>
        <div className="card metric-card">
          <div className="metric-title">Connected Clients</div>
          <div className="metric-row">
            <div className="metric"><span className="metric-value">{cards?.clientsConnected || "0"}</span><span className="metric-label">CURRENT</span></div>
            <div className="metric"><span className="metric-value">{cards?.previousClients || "0"}</span><span className="metric-label">PREVIOUS</span></div>
          </div>
        </div>
        <div className="card metric-card">
          <div className="metric-title">SSIDs Collected</div>
          <div className="metric-row">
            <div className="metric"><span className="metric-value">{cards?.ssidsSeen?.currentSSIDs || "0"}</span><span className="metric-label">SESSION</span></div>
            <div className="metric"><span className="metric-value">{cards?.ssidsSeen?.totalSSIDs || "0"}</span><span className="metric-label">TOTAL</span></div>
          </div>
        </div>
      </div>

      <div className="dash-grid" style={{ marginTop: 16 }}>
        <div>
          <Card title="Connected Clients">
            {clients.length === 0 ? <Empty>No Clients</Empty> : (
              <div className="table-wrap">
                <table className="mat">
                  <thead><tr><th>MAC</th><th>SSID</th><th>BSSID</th><th>Signal</th></tr></thead>
                  <tbody>
                    {clients.map((c) => (
                      <tr key={c.client_mac}>
                        <td className="monospace">{c.client_mac}</td>
                        <td>{c.client_ssid || "—"}</td>
                        <td className="monospace">{c.client_bssid || "—"}</td>
                        <td>{c.signal ?? 0} dBm</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            )}
          </Card>

          <Card title="Campaigns">
            {campaigns.length === 0 ? (
              <Empty>There are no campaigns available. <Link to="/campaigns">Try making a new campaign.</Link></Empty>
            ) : (
              <div className="stack">
                {campaigns.map((c) => (
                  <div className="row between" key={c.name}>
                    <div><b>{c.name}</b><div className="muted small">{c.description || ""}</div></div>
                    <span className={"pill " + (c.enabled ? "green" : "")}>{c.enabled ? "Enabled" : "Disabled"}</span>
                  </div>
                ))}
              </div>
            )}
          </Card>
        </div>

        <div>
          <Card title="Notifications" actions={
            <button className="icon-button small" onClick={clearNotifications} aria-label="Clear notifications"><Icon name="delete" /></button>
          }>
            {notifications.length === 0 ? <Empty>No Notifications</Empty> : (
              <div className="notif-list">
                {notifications.slice(0, 8).map((n) => (
                  <div className="notif-item" key={n.id}>
                    <span className={"notif-dot level-" + (n.level || 4)} />
                    <div className="notif-body">
                      <div className="notif-message">{n.message}</div>
                      <div className="notif-meta">{n.module_name || n.module || "System"} · {timeAgo(n.timestamp)}</div>
                    </div>
                    <button className="icon-button small" onClick={() => removeNotification(n.id)}><Icon name="close" /></button>
                  </div>
                ))}
              </div>
            )}
          </Card>

          <Card title="Wireless Landscape" actions={
            <button className="icon-button small" onClick={loadSummary} aria-label="Refresh"><Icon name="refresh" /></button>
          }>
            {!summary || summary.numAps + summary.numClients === 0 ? (
              <Empty>No Wireless Data. <Link to="/recon">Try a Recon Scan.</Link></Empty>
            ) : (
              <>
                <div className="chart-wrap" style={{ height: 210 }}>
                  <DoughnutChart
                    key={theme}
                    labels={["Access Points", "Associated Clients", "Unassociated"]}
                    values={[summary.numAps, summary.numAssociatedClients, Math.max(0, summary.numUnassociatedClients)]}
                    colors={["#43a047", "#1e88e5", "#8e24aa"]}
                  />
                </div>
                <div className="chart-legend">
                  <span className="legend-item"><i className="legend-swatch" style={{ background: "#43a047" }} />APs</span>
                  <span className="legend-item"><i className="legend-swatch" style={{ background: "#1e88e5" }} />Clients</span>
                  <span className="legend-item"><i className="legend-swatch" style={{ background: "#8e24aa" }} />Unassociated</span>
                </div>
                {encValues.length > 0 && (
                  <>
                    <div className="divider" />
                    <div className="small muted" style={{ marginBottom: 6 }}>Encryption</div>
                    <div className="chart-wrap" style={{ height: 140 }}>
                      <BarChart key={theme} labels={encLabels} values={encValues} color="#1e88e5" />
                    </div>
                  </>
                )}
              </>
            )}
          </Card>
        </div>
      </div>
    </div>
  );
}
