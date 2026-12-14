import { useEffect, useMemo, useRef, useState } from "react";
import { get } from "./api";
import { Icon, useSnack } from "./components";

type SourceKey = "system" | "pineap" | "kernel";

const SOURCES: Record<SourceKey, { label: string; icon: string; path: string }> = {
  system: { label: "System", icon: "description", path: "/api/logging/system" },
  pineap: { label: "PineAP", icon: "wifi", path: "/api/logging/pineap" },
  kernel: { label: "Kernel", icon: "settings", path: "/api/settings/developer/klog" },
};

type ShellTab = { id: string; source: SourceKey };

let tabSeq = 0;
const newTabId = (source: SourceKey) => `${source}-${Date.now()}-${tabSeq++}`;

export function ShellPanel({ onClose, expanded }: { onClose: () => void; expanded: boolean }) {
  const snack = useSnack();
  const [tabs, setTabs] = useState<ShellTab[]>(() => [{ id: newTabId("system"), source: "system" }]);
  const [activeId, setActiveId] = useState<string>(() => tabs[0]?.id || "");
  const [buffers, setBuffers] = useState<Record<string, string[]>>({});
  const [minimized, setMinimized] = useState(false);
  const [tall, setTall] = useState(false);
  const [showSources, setShowSources] = useState(false);
  const [pollNonce, setPollNonce] = useState(0);
  const [paused, setPaused] = useState<Record<string, boolean>>({});
  const pausedRef = useRef<Record<string, boolean>>({});
  const offsets = useRef<Record<string, number>>({});
  const output = useRef<HTMLPreElement>(null);
  const active = tabs.find((t) => t.id === activeId) || tabs[0];
  const activeSource = active ? SOURCES[active.source] : null;
  const lines = active ? (buffers[active.id] || []) : [];
  const activePaused = active ? !!paused[active.id] : false;

  useEffect(() => {
    let stopped = false;
    const live = new Set(tabs.map((t) => t.id));
    for (const id of Object.keys(offsets.current)) {
      if (!live.has(id)) delete offsets.current[id];
    }
    const poll = async () => {
      for (const tab of tabs) {
        if (stopped) return;
        if (pausedRef.current[tab.id]) continue;
        const known = offsets.current[tab.id];
        const query = known === undefined ? "" : `&offset=${known}`;
        try {
          const r = await get<{ offset?: number; reset?: boolean; lines: string[] }>(
            `/api/logging/tail?source=${tab.source}${query}`);
          if (typeof r?.offset === "number") offsets.current[tab.id] = r.offset;
          if (Array.isArray(r?.lines)) {
            setBuffers((prev) => ({
              ...prev,
              [tab.id]: r.reset
                ? r.lines.slice(-1000)
                : [...(prev[tab.id] || []), ...r.lines].slice(-1000),
            }));
          }
        } catch { /* keep the tab alive and retry */ }
      }
    };
    poll();
    const timer = window.setInterval(poll, 3000);
    return () => { stopped = true; window.clearInterval(timer); };
  }, [tabs, pollNonce]);

  useEffect(() => {
    const el = output.current;
    if (el) el.scrollTop = el.scrollHeight;
  }, [lines.length, activeId, minimized, tall]);

  useEffect(() => {
    if (!activeId && tabs.length) setActiveId(tabs[0].id);
  }, [tabs, activeId]);

  const addTab = (source: SourceKey) => {
    const existing = tabs.find((t) => t.source === source);
    if (existing) {
      setActiveId(existing.id);
    } else {
      const tab = { id: newTabId(source), source };
      setTabs((prev) => [...prev, tab]);
      setActiveId(tab.id);
    }
    setShowSources(false);
    setMinimized(false);
  };

  const closeTab = (id: string) => {
    delete offsets.current[id];
    delete pausedRef.current[id];
    setPaused((prev) => { const next = { ...prev }; delete next[id]; return next; });
    setTabs((prev) => {
      const next = prev.filter((t) => t.id !== id);
      if (id === activeId) setActiveId(next.length ? next[0].id : "");
      return next;
    });
    setBuffers((prev) => {
      const next = { ...prev };
      delete next[id];
      return next;
    });
  };

  const clear = () => {
    if (!active) return;
    if (activePaused) {
      delete pausedRef.current[active.id];
      delete offsets.current[active.id];
      setPaused((prev) => { const next = { ...prev }; delete next[active.id]; return next; });
      setPollNonce((n) => n + 1);
      return;
    }
    pausedRef.current[active.id] = true;
    setPaused((prev) => ({ ...prev, [active.id]: true }));
    setBuffers((prev) => ({ ...prev, [active.id]: [] }));
  };

  const copy = async () => {
    if (!lines.length) { snack("Nothing to copy", true); return; }
    try {
      await navigator.clipboard.writeText(lines.join("\n"));
      snack("Console copied");
    } catch {
      snack("Could not copy console", true);
    }
  };

  const download = () => {
    if (!lines.length) { snack("Nothing to save", true); return; }
    const blob = new Blob([lines.join("\n") + "\n"], { type: "text/plain" });
    const a = document.createElement("a");
    a.href = URL.createObjectURL(blob);
    a.download = `${activeSource?.label.toLowerCase() || "console"}-${new Date().toISOString().replace(/[:.]/g, "-")}.log`;
    a.click();
    URL.revokeObjectURL(a.href);
  };

  if (minimized) {
    return (
      <div className={"shell-mini" + (expanded ? " expanded" : "")} role="region" aria-label="Console minimized">
        <button className="shell-mini-main" onClick={() => setMinimized(false)}>
          <Icon name="code" />
          <span>{activeSource?.label || "Console"}</span>
          <span className="shell-mini-live" />
        </button>
        <button className="shell-mini-btn" onClick={() => setMinimized(false)} aria-label="Restore console">
          <Icon name="chevron_right" />
        </button>
        <button className="shell-mini-btn" onClick={onClose} aria-label="Close console"><Icon name="close" /></button>
      </div>
    );
  }

  return (
    <section className={"shell-panel" + (expanded ? " expanded" : "") + (tall ? " tall" : "")} role="region" aria-label="Web console">
      <header className="shell-head">
        <div className="shell-tabs">
          {tabs.map((tab) => (
            <button key={tab.id} className={"shell-tab" + (tab.id === activeId ? " active" : "")}
              onClick={() => setActiveId(tab.id)}>
              <Icon name={SOURCES[tab.source].icon} />
              <span>{SOURCES[tab.source].label}</span>
              <span className="shell-tab-close" role="button" tabIndex={0} aria-label={`Close ${SOURCES[tab.source].label} tab`}
                onClick={(e) => { e.stopPropagation(); closeTab(tab.id); }}
                onKeyDown={(e) => { if (e.key === "Enter" || e.key === " ") { e.stopPropagation(); closeTab(tab.id); } }}>
                <Icon name="close" />
              </span>
            </button>
          ))}
          <button className="shell-add" onClick={() => setShowSources((v) => !v)} aria-label="Add console tab">
            <Icon name="add" />
          </button>
          {showSources && (
            <div className="shell-source-menu">
              {(Object.keys(SOURCES) as SourceKey[]).map((key) => (
                <button key={key} onClick={() => addTab(key)}>
                  <Icon name={SOURCES[key].icon} />
                  {SOURCES[key].label} log
                </button>
              ))}
            </div>
          )}
        </div>
        <div className="shell-actions">
          <button onClick={clear} title={activePaused ? "Resume" : "Clear and pause"}>
            <Icon name={activePaused ? "refresh" : "delete_sweep"} />
          </button>
          <button onClick={copy} title="Copy"><Icon name="content_copy" /></button>
          <button onClick={download} title="Download"><Icon name="file_download" /></button>
          <button onClick={() => setTall((v) => !v)} title={tall ? "Normal height" : "Taller"}><Icon name="fullscreen" /></button>
          <button onClick={() => setMinimized(true)} title="Minimize"><Icon name="keyboard_arrow_down" /></button>
          <button onClick={onClose} title="Close"><Icon name="close" /></button>
        </div>
      </header>

      <pre ref={output} className="shell-output">
        {lines.length ? lines.join("\n") : activePaused ? "Paused — press Resume to continue." : "Waiting for log output…"}
      </pre>

      <div className="shell-mobile-actions">
        <button onClick={clear}>
          <Icon name={activePaused ? "refresh" : "delete_sweep"} />
          <span>{activePaused ? "Resume" : "Clear"}</span>
        </button>
        <button onClick={copy}><Icon name="content_copy" /><span>Copy</span></button>
        <button onClick={download}><Icon name="file_download" /><span>Save</span></button>
        <button onClick={() => setMinimized(true)}><Icon name="keyboard_arrow_down" /><span>Hide</span></button>
        <button onClick={onClose}><Icon name="close" /><span>Close</span></button>
      </div>
    </section>
  );
}
