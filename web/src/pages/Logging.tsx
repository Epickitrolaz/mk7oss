import { useEffect, useRef, useState } from "react";
import { apiUrl, del, get, getToken, put } from "../api";
import { Card, Dialog, Empty, Icon, PageTabs, timeAgo, useSnack } from "../components";

type Notification = { id: number; message: string; level: number; module_name?: string; module?: string; timestamp?: number };

export function LoggingPage({ tab: initialTab = "activity" }: { tab?: "activity" | "system" }) {
  const snack = useSnack();
  const [tab, setTab] = useState<"activity" | "system">(initialTab);
  useEffect(() => { setTab(initialTab); }, [initialTab]);
  const [notifications, setNotifications] = useState<Notification[]>([]);
  const [lines, setLines] = useState<string[]>([]);
  const [showSettings, setShowSettings] = useState(false);
  const box = useRef<HTMLDivElement>(null);

  const load = async () => {
    try {
      const r = await get<Notification[]>("/api/notifications");
      setNotifications(Array.isArray(r) ? r : []);
    } catch { /* ignore */ }
  };

  useEffect(() => {
    document.title = "WiFi Pineapple";
    load();
    const es = new EventSource(apiUrl(`/api/logging/system?token=${encodeURIComponent(getToken())}`));
    es.onmessage = (e) => setLines((l) => [...l.slice(-1000), e.data]);
    es.onerror = () => es.close();
    return () => es.close();
  }, []);
  useEffect(() => {
    if (box.current) box.current.scrollTop = box.current.scrollHeight;
  }, [lines]);

  const clear = async () => {
    try { await del("/api/notifications"); setNotifications([]); snack("Cleared activity log"); }
    catch (e: any) { snack(e.message, true); }
  };
  const markRead = async () => {
    try { await put("/api/notifications/read"); load(); } catch { /* ignore */ }
  };

  return (
    <div className="page">
      <PageTabs items={[
        { key: "activity", label: "Activity", icon: "timeline", to: "/logging" },
        { key: "system", label: "System Logs", icon: "show_chart", to: "/logging/system" },
      ]} />
      {tab === "activity" ? (
        <Card title="Activity Log" actions={
          <button className="icon-button" onClick={() => setShowSettings(true)}><Icon name="settings" /></button>
        }>
          {notifications.length === 0 ? <Empty>No activity recorded.</Empty> : (
            <div className="table-wrap">
              <table className="mat">
                <thead><tr><th>Time</th><th>Module</th><th>Message</th><th></th></tr></thead>
                <tbody>
                  {notifications.map((n) => (
                    <tr key={n.id}>
                      <td className="muted">{n.timestamp ? new Date(n.timestamp * 1000).toLocaleString() : timeAgo(n.timestamp)}</td>
                      <td>{n.module_name || n.module || "System"}</td>
                      <td>{n.message}</td>
                      <td className="right"><button className="icon-button small" onClick={async () => { await del(`/api/notifications/${n.id}`); load(); }}><Icon name="close" /></button></td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>
          )}
        </Card>
      ) : (
        <Card title="System Logs" actions={
          <button className="icon-button" onClick={() => setLines([])}><Icon name="delete_sweep" /></button>
        }>
          <div ref={box} className="monospace" style={{ background: "#111", color: "#d7ffd7", height: 460, overflow: "auto", padding: 12, borderRadius: 4, fontSize: 12 }}>
            {lines.length === 0 ? "Waiting for log output…" : lines.map((l, i) => <div key={i}>{l}</div>)}
          </div>
        </Card>
      )}

      {showSettings && (
        <Dialog title="Activity Log Settings" onClose={() => setShowSettings(false)}
          actions={<button className="btn" onClick={() => setShowSettings(false)}>Close</button>}>
          <div className="stack">
            <button className="btn btn-flat" style={{ justifyContent: "flex-start" }} onClick={markRead}>
              <Icon name="done_all" /> Mark all as read
            </button>
            <button className="btn btn-danger" style={{ justifyContent: "flex-start" }} onClick={clear}>
              <Icon name="delete" /> Clear activity log
            </button>
          </div>
        </Dialog>
      )}
    </div>
  );
}
