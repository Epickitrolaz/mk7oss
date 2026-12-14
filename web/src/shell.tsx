import { useEffect, useRef, useState, type PointerEvent as ReactPointerEvent } from "react";
import { Terminal } from "@xterm/xterm";
import { FitAddon } from "@xterm/addon-fit";
import "@xterm/xterm/css/xterm.css";
import { apiUrl, getToken } from "./api";
import { Icon } from "./components";

type ShellTab = { id: string; label: string };
let tabSeq = 0;
const newTabId = () => `shell-${Date.now()}-${tabSeq++}`;

export function ShellPanel({ onClose, expanded }: { onClose: () => void; expanded: boolean }) {
  const [tabs, setTabs] = useState<ShellTab[]>([{ id: newTabId(), label: "Shell 1" }]);
  const [activeId, setActiveId] = useState(() => tabs[0].id);
  const [minimized, setMinimized] = useState(false);
  const [height, setHeight] = useState<number | null>(null);
  const panel = useRef<HTMLElement>(null);
  const counter = useRef(1);
  const active = tabs.find((t) => t.id === activeId) || tabs[0];

  const addTab = () => {
    counter.current += 1;
    const tab = { id: newTabId(), label: `Shell ${counter.current}` };
    setTabs((prev) => [...prev, tab]);
    setActiveId(tab.id);
    setMinimized(false);
  };

  const closeTab = (id: string) => {
    if (tabs.length === 1) { onClose(); return; }
    const next = tabs.filter((t) => t.id !== id);
    setTabs(next);
    if (id === activeId) setActiveId(next[0].id);
  };

  const startResize = (e: ReactPointerEvent<HTMLDivElement>) => {
    e.preventDefault();
    const startY = e.clientY;
    const startH = panel.current?.getBoundingClientRect().height || 320;
    const maxH = () => window.innerHeight - (window.innerWidth <= 760 ? 58 : 0) - 64;
    const move = (ev: PointerEvent) => {
      setMinimized(false);
      setHeight(Math.max(180, Math.min(maxH(), startH + startY - ev.clientY)));
    };
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };

  return (
    <section ref={panel} style={height ? { height } : undefined}
      className={"shell-panel" + (minimized ? " minimized" : "") + (expanded ? " expanded" : "")}
      role="region" aria-label="Root shell">
      {!minimized && <div className="shell-resize" onPointerDown={startResize} title="Drag to resize" />}
      {minimized ? (
        <div className="shell-mini-head">
          <button className="shell-mini-main" onClick={() => setMinimized(false)}>
            <Icon name="code" />
            <span>{active?.label || "Shell"}</span>
            <span className="shell-mini-live" />
          </button>
          <button className="shell-icon-btn" onClick={() => setMinimized(false)} aria-label="Restore shell">
            <Icon name="chevron_right" />
          </button>
          <button className="shell-icon-btn" onClick={onClose} aria-label="Close shell"><Icon name="close" /></button>
        </div>
      ) : (
        <header className="shell-head">
          <div className="shell-tabs">
            {tabs.map((tab) => (
              <button key={tab.id} className={"shell-tab" + (tab.id === activeId ? " active" : "")}
                onClick={() => setActiveId(tab.id)}>
                <Icon name="code" />
                <span>{tab.label}</span>
                <span className="shell-tab-close" role="button" tabIndex={0} aria-label={`Close ${tab.label}`}
                  onClick={(e) => { e.stopPropagation(); closeTab(tab.id); }}
                  onKeyDown={(e) => { if (e.key === "Enter" || e.key === " ") { e.stopPropagation(); closeTab(tab.id); } }}>
                  <Icon name="close" />
                </span>
              </button>
            ))}
            <button className="shell-add" onClick={addTab} aria-label="New shell tab"><Icon name="add" /></button>
          </div>
          <div className="shell-head-actions">
            <button className="shell-icon-btn" onClick={() => setMinimized(true)} aria-label="Minimize shell">
              <Icon name="keyboard_arrow_down" />
            </button>
            <button className="shell-icon-btn" onClick={onClose} aria-label="Close shell"><Icon name="close" /></button>
          </div>
        </header>
      )}
      <div className="shell-terminal-area">
        {tabs.map((tab) => (
          <TerminalSession key={tab.id} active={tab.id === activeId} />
        ))}
      </div>
    </section>
  );
}

function TerminalSession({ active }: { active: boolean }) {
  const host = useRef<HTMLDivElement>(null);
  const term = useRef<Terminal | null>(null);
  const fit = useRef<FitAddon | null>(null);
  const ws = useRef<WebSocket | null>(null);
  const activeRef = useRef(active);
  const ctrlRef = useRef(false);
  const [ctrlArmed, setCtrlArmed] = useState(false);

  const sendRaw = (text: string) => {
    const socket = ws.current;
    if (socket && socket.readyState === WebSocket.OPEN) {
      socket.send(new TextEncoder().encode(text));
    }
  };

  const key = (text: string) => (e: ReactPointerEvent<HTMLButtonElement>) => {
    e.preventDefault();
    sendRaw(text);
    term.current?.focus();
  };

  useEffect(() => {
    activeRef.current = active;
    if (active) {
      window.setTimeout(() => {
        if (!host.current || host.current.clientWidth < 20) return;
        try { fit.current?.fit(); } catch { /* ignore */ }
        term.current?.focus();
      }, 60);
    }
  }, [active]);

  useEffect(() => {
    if (!host.current) return;
    const t = new Terminal({
      cursorBlink: true,
      fontSize: 13,
      fontFamily: 'ui-monospace, SFMono-Regular, Menlo, Consolas, monospace',
      scrollback: 5000,
      theme: {
        background: "#0f1216", foreground: "#d8e6d8", cursor: "#8be08b",
        selectionBackground: "rgba(100,181,246,.35)", black: "#101317",
        brightBlack: "#66707a", white: "#d8e6d8", brightWhite: "#ffffff",
      },
    });
    const f = new FitAddon();
    t.loadAddon(f);
    t.open(host.current);
    term.current = t;
    fit.current = f;
    try { f.fit(); } catch { /* ignore */ }

    const proto = location.protocol === "https:" ? "wss" : "ws";
    const socket = new WebSocket(`${proto}://${location.host}${apiUrl("/ws/terminal")}?token=${encodeURIComponent(getToken())}`);
    socket.binaryType = "arraybuffer";
    ws.current = socket;

    socket.onopen = () => {
      try { f.fit(); } catch { /* ignore */ }
      socket.send(JSON.stringify({ type: "resize", cols: t.cols, rows: t.rows }));
      if (activeRef.current) t.focus();
    };
    socket.onmessage = (ev) => {
      if (ev.data instanceof ArrayBuffer) t.write(new Uint8Array(ev.data));
      else t.write(String(ev.data));
    };
    socket.onclose = () => {
      t.write("\r\n\x1b[33m[session closed]\x1b[0m\r\n");
    };
    socket.onerror = () => {
      t.write("\r\n\x1b[31m[connection error]\x1b[0m\r\n");
    };

    t.onData((data) => {
      if (ctrlRef.current && data.length === 1) {
        const code = data.toUpperCase().charCodeAt(0);
        sendRaw(code >= 64 && code <= 95 ? String.fromCharCode(code - 64) : data);
        ctrlRef.current = false;
        setCtrlArmed(false);
        return;
      }
      sendRaw(data);
    });
    t.onResize(({ cols, rows }) => {
      const s = ws.current;
      if (s && s.readyState === WebSocket.OPEN) s.send(JSON.stringify({ type: "resize", cols, rows }));
    });

    const ro = new ResizeObserver(() => {
      if (!activeRef.current || !host.current || host.current.clientWidth < 20) return;
      window.requestAnimationFrame(() => { try { f.fit(); } catch { /* ignore */ } });
    });
    ro.observe(host.current);

    const onWindow = () => { if (activeRef.current) { try { f.fit(); } catch { /* ignore */ } } };
    window.addEventListener("resize", onWindow);

    return () => {
      ro.disconnect();
      window.removeEventListener("resize", onWindow);
      socket.close();
      t.dispose();
      ws.current = null;
      term.current = null;
    };
  }, []);

  const toggleCtrl = (e: ReactPointerEvent<HTMLButtonElement>) => {
    e.preventDefault();
    ctrlRef.current = !ctrlRef.current;
    setCtrlArmed(ctrlRef.current);
    term.current?.focus();
  };

  return (
    <div className={"shell-session" + (active ? " active" : "")}>
      <div className="shell-term-host" ref={host} onClick={() => term.current?.focus()} />
      <div className="shell-keys" role="toolbar" aria-label="Terminal keys">
        <button className={ctrlArmed ? "armed" : ""} onPointerDown={toggleCtrl}>Ctrl</button>
        <button onPointerDown={key("\x1b")}>Esc</button>
        <button onPointerDown={key("\t")}>Tab</button>
        <button onPointerDown={key("\x1b[A")} aria-label="Arrow up">↑</button>
        <button onPointerDown={key("\x1b[D")} aria-label="Arrow left">←</button>
        <button onPointerDown={key("\x1b[B")} aria-label="Arrow down">↓</button>
        <button onPointerDown={key("\x1b[C")} aria-label="Arrow right">→</button>
        <button onPointerDown={key("\x03")} aria-label="Control C">^C</button>
        <button onPointerDown={key("\x04")} aria-label="Control D">^D</button>
        <button onPointerDown={key("\r")} aria-label="Enter">↵</button>
      </div>
    </div>
  );
}
