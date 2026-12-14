import { useEffect, useMemo, useRef, useState, type MouseEvent } from "react";
import { Link, NavLink, Outlet, useLocation, useNavigate } from "react-router-dom";
import { useAuth } from "./auth";
import { useTheme } from "./theme";
import { apiUrl, get, getToken, post, del, put } from "./api";
import { Dialog, Icon, Logo, PineappleMark, useInterval, timeAgo, useSnack } from "./components";

const nav = [
  { to: "/dashboard", label: "Dashboard", icon: "dashboard" },
  { to: "/campaigns", label: "Campaigns", icon: "work" },
  { to: "/pineap", label: "PineAP", icon: "wifi" },
  { to: "/recon", label: "Recon", icon: "visibility" },
  { to: "/logging", label: "Logging", icon: "description" },
];

type Notification = {
  id: number; message: string; level: number; module_name?: string; module?: string;
  displayed?: boolean; read?: boolean; timestamp?: number;
};

type ReconStatus = {
  scanRunning: boolean; captureRunning: boolean; continuous: boolean;
  scanPercent: number; scanID: number; scanDuration: number; band: number;
};
type CertStatus = { installed: boolean; generating?: boolean };
type RunningTask = {
  id: string; kind: "scan" | "handshake" | "cert";
  title: string; detail?: string; progress?: number;
};

function bandLabel(band: number) {
  return band === 1 ? "5 GHz" : band === 2 ? "2.4 + 5 GHz" : "2.4 GHz";
}

export function Layout() {
  const { status, logout } = useAuth();
  const { theme, toggleTheme } = useTheme();
  const navigate = useNavigate();
  const location = useLocation();
  const snack = useSnack();
  const [expanded, setExpanded] = useState(() => localStorage.getItem("mk7_sidenav") === "1");
  const [notifications, setNotifications] = useState<Notification[]>([]);
  const [tasks, setTasks] = useState<RunningTask[]>([]);
  const [showNotifications, setShowNotifications] = useState(false);
  const [showAbout, setShowAbout] = useState(false);
  const [showConsole, setShowConsole] = useState(false);
  const [showMenu, setShowMenu] = useState(false);
  const [activity, setActivity] = useState<Notification | null>(null);
  const activityTimer = useRef<number | undefined>(undefined);
  const lastSeenId = useRef<number>(Number(localStorage.getItem("mk7_last_notif") || 0));

  const unread = notifications.filter((n) => !n.read).length;

  const loadNotifications = async () => {
    try {
      const list = await get<Notification[]>("/api/notifications");
      if (!Array.isArray(list)) return;
      setNotifications(list);
      // Only announce a notification once.  `displayed` is persisted on the
      // device, so dismissing the banner cannot bring it back on the next
      // poll or in another browser.
      const fresh = list.find((n) => !n.displayed && !n.read && n.id > lastSeenId.current);
      if (fresh) {
        lastSeenId.current = fresh.id;
        localStorage.setItem("mk7_last_notif", String(fresh.id));
        setActivity(fresh);
        window.clearTimeout(activityTimer.current);
        activityTimer.current = window.setTimeout(() => setActivity(null), 9000);
        put(`/api/notifications/${fresh.id}/displayed`).catch(() => { /* ignore */ });
      }
    } catch { /* ignore */ }
  };

  const loadTasks = async () => {
    const next: RunningTask[] = [];
    try {
      const s = await get<ReconStatus>("/api/recon/status");
      if (s.scanRunning) {
        next.push({
          id: "recon-scan", kind: "scan",
          title: `Recon scan #${s.scanID}`,
          detail: `${bandLabel(s.band)}${s.continuous ? " · continuous" : ` · ${s.scanDuration}s scan`}`,
          progress: s.continuous ? undefined : s.scanPercent,
        });
      }
      if (s.captureRunning) {
        next.push({ id: "handshake", kind: "handshake", title: "Capturing handshake", detail: "Waiting for EAPOL frames" });
      }
    } catch { /* ignore */ }
    try {
      const c = await get<CertStatus>("/api/pineap/enterprise/cert");
      if (c.generating) {
        next.push({ id: "cert", kind: "cert", title: "Generating enterprise certificate", detail: "RSA 2048-bit · self-signed" });
      }
    } catch { /* ignore */ }
    setTasks(next);
  };

  useEffect(() => { loadNotifications(); loadTasks(); }, []);
  useInterval(loadNotifications, 7000);
  useInterval(loadTasks, 3000);

  useEffect(() => {
    localStorage.setItem("mk7_sidenav", expanded ? "1" : "0");
  }, [expanded]);

  useEffect(() => {
    document.body.style.overflow = showNotifications || showAbout || showConsole || showMenu ? "hidden" : "";
  }, [showNotifications, showAbout, showConsole, showMenu]);

  const markAllRead = async () => {
    try { await put("/api/notifications/read"); } catch { /* ignore */ }
    setNotifications((ns) => ns.map((n) => ({ ...n, read: true, displayed: true })));
    setShowNotifications(false);
  };

  const clearNotifications = async () => {
    try { await del("/api/notifications"); } catch { /* ignore */ }
    setNotifications([]);
    setShowNotifications(false);
  };

  const removeNotification = async (id: number) => {
    try { await del(`/api/notifications/${id}`); } catch { /* ignore */ }
    setNotifications((ns) => ns.filter((n) => n.id !== id));
  };

  const openActivity = () => {
    setShowNotifications(true);
    setActivity(null);
    window.clearTimeout(activityTimer.current);
    if (activity) {
      lastSeenId.current = Math.max(lastSeenId.current, activity.id);
      localStorage.setItem("mk7_last_notif", String(lastSeenId.current));
      put(`/api/notifications/${activity.id}`).catch(() => { /* ignore */ });
    }
  };

  const dismissActivity = (e: MouseEvent) => {
    e.stopPropagation();
    if (activity) {
      lastSeenId.current = Math.max(lastSeenId.current, activity.id);
      localStorage.setItem("mk7_last_notif", String(lastSeenId.current));
      put(`/api/notifications/${activity.id}`).catch(() => { /* ignore */ });
    }
    window.clearTimeout(activityTimer.current);
    setActivity(null);
  };

  const changeTheme = () => {
    toggleTheme().catch(() => snack("Could not save the theme", true));
  };

  const onLogout = async () => {
    await logout();
    navigate("/login");
  };

  const reboot = async () => {
    setShowMenu(false);
    if (!window.confirm("Reboot the WiFi Pineapple?")) return;
    try {
      await post("/api/reboot", {});
      snack("Rebooting…");
    } catch (e: any) {
      snack(e.message || "Reboot failed", true);
    }
  };

  const title = status?.versionString || status?.version || "";
  const sectionActive = (to: string) =>
    to === "/pineap" ? location.pathname.startsWith("/pineap")
      : to === "/recon" ? location.pathname.startsWith("/recon")
      : to === "/settings" ? location.pathname.startsWith("/settings")
      : location.pathname === to;

  return (
    <>
      <header className="toolbar">
        <div className="brand">
          <div className="brand-logo"><Logo size={44} variant="white" /></div>
          <div className="brand-text">
            <span className="brand-title">WiFi Pineapple</span>
            <span className="brand-version">Version {title}</span>
          </div>
        </div>
        <div className="toolbar-spacer" />
        {activity && (
          <div className="activity-wrap">
            <div className="activity-pill" onClick={openActivity} title="Open notifications">
              {unread > 0 && <span className="count">{unread}</span>}
              <Icon name="notifications_active" />
              <span className="msg">{activity.message}</span>
              <button className="activity-close" onClick={dismissActivity} aria-label="Dismiss">
                <Icon name="close" />
              </button>
            </div>
          </div>
        )}
        <button className="toolbar-btn" onClick={changeTheme} aria-label="Toggle dark mode"
          title={theme === "dark" ? "Switch to light mode" : "Switch to dark mode"}>
          <Icon name={theme === "dark" ? "brightness_7" : "brightness_4"} />
        </button>
        <button className="toolbar-btn" onClick={() => setShowNotifications(true)} aria-label="Notifications and running tasks">
          <Icon name="notifications" />
          {tasks.length > 0 && <span className="task-live-dot" />}
          {unread > 0 && <span className="badge">{unread > 99 ? "99+" : unread}</span>}
        </button>
        <button className="toolbar-btn" onClick={() => setShowAbout(true)} aria-label="About">
          <Icon name="info" className="info-icon" />
        </button>
        <button className="toolbar-btn" onClick={() => setShowConsole(true)} aria-label="Console">
          <Icon name="code" />
        </button>
        <button className="toolbar-btn" onClick={() => setShowMenu(true)} aria-label="Menu">
          <Icon name="more_vert" />
        </button>
      </header>

      <aside className={"sidenav" + (expanded ? " expanded" : "")}>
        <div className="nav-list">
          {nav.map((n) => (
            <button key={n.to} className={"nav-item" + (sectionActive(n.to) ? " active" : "")}
              onClick={() => navigate(n.to)} title={n.label}>
              <Icon name={n.icon} />
              <span className="label">{n.label}</span>
            </button>
          ))}
        </div>
        <div className="nav-bottom">
          <button className={"nav-item" + (sectionActive("/settings") ? " active" : "")}
            onClick={() => navigate("/settings")} title="Settings">
            <Icon name="settings" />
            <span className="label">Settings</span>
          </button>
          <button className="nav-item nav-chevron" onClick={() => setExpanded(!expanded)}>
            <Icon name={expanded ? "chevron_left" : "chevron_right"} />
            <span className="label">{expanded ? "Close" : ""}</span>
          </button>
        </div>
      </aside>

      <main className={"main" + (expanded ? " expanded" : "")}>
        <Outlet />
      </main>

      {showNotifications && (
        <Dialog title="Notifications" subtitle={tasks.length ? `${tasks.length} task${tasks.length === 1 ? "" : "s"} running` : undefined}
          onClose={() => setShowNotifications(false)}
          actions={<>
            {notifications.length > 0 && <button className="btn btn-flat" onClick={clearNotifications}>Clear all</button>}
            {unread > 0 && <button className="btn btn-flat" onClick={markAllRead}>Mark all read</button>}
            <button className="btn" onClick={() => setShowNotifications(false)}>Close</button>
          </>}>
          {tasks.length > 0 && (
            <>
              <div className="dialog-section-title">Running tasks</div>
              <div className="task-list">
                {tasks.map((t) => (
                  <div className="task-item" key={t.id}>
                    <span className={"task-icon task-icon-" + t.kind}>
                      <Icon name={t.kind === "scan" ? "wifi" : "vpn_key"} />
                    </span>
                    <div className="task-body">
                      <div className="task-title">{t.title}</div>
                      {t.detail && <div className="task-meta">{t.detail}</div>}
                      {t.progress != null && (
                        <div className="progress task-progress"><i style={{ width: `${t.progress}%` }} /></div>
                      )}
                    </div>
                    <span className="task-state">{t.progress != null ? `${t.progress}%` : "Running"}</span>
                  </div>
                ))}
              </div>
              <div className="divider" />
            </>
          )}
          {notifications.length === 0 && tasks.length === 0 ? <div className="empty">No notifications or running tasks.</div> : null}
          {notifications.length > 0 && (
            <div className="notif-list">
              {notifications.map((n) => (
                <div className="notif-item" key={n.id}>
                  <span className={"notif-dot level-" + (n.level || 4)} />
                  <div className="notif-body">
                    <div className="notif-message">{n.message}</div>
                    <div className="notif-meta">{n.module_name || n.module || "System"} · {timeAgo(n.timestamp)}</div>
                  </div>
                  <button className="icon-button small" onClick={() => removeNotification(n.id)} aria-label="Dismiss">
                    <Icon name="close" />
                  </button>
                </div>
              ))}
            </div>
          )}
        </Dialog>
      )}

      {showAbout && (
        <Dialog title="WiFi Pineapple" onClose={() => setShowAbout(false)}
          actions={<button className="btn btn-primary" onClick={() => setShowAbout(false)}>Close</button>}>
          <div className="row" style={{ gap: 20 }}>
            <Logo size={96} variant={theme === "dark" ? "white" : "black"} />
            <div className="kv">
              <span className="k">Firmware</span><span>{title || "2.1.3"}</span>
              <span className="k">Device</span><span>{status?.device || "standard"}</span>
              <span className="k">Hostname</span><span>{status?.hostname || "mk7"}</span>
              <span className="k">Uptime</span><span>{status ? Math.floor(status.uptime / 60) + " minutes" : ""}</span>
            </div>
          </div>
          <p className="muted" style={{ marginTop: 16 }}>
            Independent reimplementation of the Mark VII userspace.{" "}
            <a href="https://github.com/Epickitrolaz/mk7oss" target="_blank" rel="noreferrer">Project source</a>
          </p>
        </Dialog>
      )}

      {showConsole && <ConsoleDialog onClose={() => setShowConsole(false)} />}

      {showMenu && (
        <Dialog title="Menu" onClose={() => setShowMenu(false)} small
          actions={<button className="btn" onClick={() => setShowMenu(false)}>Cancel</button>}>
          <div className="stack">
            <a className="btn btn-flat" href="https://github.com/Epickitrolaz/mk7oss" target="_blank" rel="noreferrer"
              style={{ justifyContent: "flex-start" }}><Icon name="library_books" /> Project documentation</a>
            <button className="btn btn-flat" style={{ justifyContent: "flex-start" }} onClick={reboot}>
              <Icon name="power_settings_new" /> Reboot
            </button>
            <button className="btn btn-flat" style={{ justifyContent: "flex-start" }} onClick={onLogout}>
              <Icon name="exit_to_app" /> Sign out
            </button>
          </div>
        </Dialog>
      )}
    </>
  );
}

function ConsoleDialog({ onClose }: { onClose: () => void }) {
  const [lines, setLines] = useState<string[]>([]);
  const [input, setInput] = useState("");
  const box = useRef<HTMLDivElement>(null);

  useEffect(() => {
    const es = new EventSource(apiUrl(`/api/logging/system?token=${encodeURIComponent(getToken())}`));
    es.onmessage = (e) => setLines((l) => [...l.slice(-500), e.data]);
    es.onerror = () => es.close();
    return () => es.close();
  }, []);

  useEffect(() => {
    if (box.current) box.current.scrollTop = box.current.scrollHeight;
  }, [lines]);

  return (
    <Dialog title="Console" subtitle="System log" onClose={onClose} wide
      actions={<button className="btn" onClick={onClose}>Close</button>}>
      <div ref={box} className="monospace" style={{ background: "#111", color: "#d7ffd7", height: 360, overflow: "auto", padding: 12, borderRadius: 4, fontSize: 12 }}>
        {lines.length === 0 ? "Waiting for log output…" : lines.map((l, i) => <div key={i}>{l}</div>)}
      </div>
      <div className="row" style={{ marginTop: 8 }}>
        <input className="monospace" style={{ flex: 1, padding: 8, border: "1px solid #ddd", borderRadius: 4 }}
          value={input} onChange={(e) => setInput(e.target.value)} placeholder="Console input is not available in this build"
          disabled />
        <button className="btn btn-primary" disabled>Send</button>
      </div>
    </Dialog>
  );
}
