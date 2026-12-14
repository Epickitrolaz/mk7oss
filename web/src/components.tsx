import React, { createContext, useContext, useEffect, useRef, useState, type ReactNode } from "react";
import { Link, useLocation } from "react-router-dom";
import {
  Chart as ChartJS, ArcElement, BarElement, CategoryScale, LinearScale, Tooltip, Legend,
} from "chart.js";
import { Doughnut, Bar } from "react-chartjs-2";

ChartJS.register(ArcElement, BarElement, CategoryScale, LinearScale, Tooltip, Legend);
ChartJS.defaults.font.family = 'Roboto, "Helvetica Neue", sans-serif';
ChartJS.defaults.color = "rgba(0,0,0,.54)";
ChartJS.defaults.font.size = 11;

export function Icon({ name, className = "", style }: { name: string; className?: string; style?: React.CSSProperties }) {
  return <span className={"material-icons " + className} style={style} aria-hidden>{name}</span>;
}

export function PineappleMark({ size = 48, color = "currentColor" }: { size?: number; color?: string }) {
  const id = React.useId().replace(/:/g, "");
  return (
    <svg viewBox="0 0 256 256" width={size} height={size} fill="none" stroke={color} aria-hidden>
      <defs>
        <clipPath id={"body" + id}>
          <path d="M128 92c24 0 38 22 38 50 0 32-14 52-38 52s-38-20-38-52c0-28 14-50 38-50Z" />
        </clipPath>
      </defs>
      <circle cx="128" cy="128" r="116" strokeWidth="10" />
      <g strokeWidth="8" strokeLinecap="round" strokeLinejoin="round">
        <path d="M128 92c24 0 38 22 38 50 0 32-14 52-38 52s-38-20-38-52c0-28 14-50 38-50Z" />
        <g clipPath={`url(#body${id})`}>
          <path d="M80 96l96 32M80 126l96 32M80 156l96 32M80 186l96 32" />
          <path d="M176 96l-96 32M176 126l-96 32M176 156l-96 32M176 186l-96 32" />
        </g>
        <path d="M122 94c-2-16-4-26-2-38M128 92V50M134 94c2-16 4-26 2-38M114 96c-8-12-14-18-20-24M142 96c8-12 14-18 20-24" />
        <path d="M86 122c-20-10-38-8-48 2M84 146c-22 0-38 12-44 26M88 170c-16 8-28 20-30 36" />
        <path d="M170 122c20-10 38-8 48 2M172 146c22 0 38 12 44 26M168 170c16 8 28 20 30 36" />
      </g>
    </svg>
  );
}

export function Logo({ size = 48, variant = "white" }: { size?: number; variant?: "white" | "black" }) {
  const [failed, setFailed] = React.useState(false);
  if (failed) return <PineappleMark size={size} color={variant === "white" ? "#fff" : "#212121"} />;
  return <img src={variant === "white" ? "./brand.svg" : "./logo.png"} width={size} height={size}
    alt="" onError={() => setFailed(true)} style={{ display: "block" }} />;
}

export function Card({ title, actions, children, className = "", noPad = false, intro }: {
  title?: ReactNode; actions?: ReactNode; children?: ReactNode; className?: string; noPad?: boolean; intro?: ReactNode;
}) {
  return (
    <section className={"card " + (noPad ? "tight " : "") + className}>
      {(title || actions) && (
        <div className="card-header" style={noPad ? { padding: "16px 16px 0", marginBottom: 0 } : undefined}>
          {typeof title === "string" ? <h2 className="card-title">{title}</h2> : title}
          {actions && <div className="card-actions">{actions}</div>}
        </div>
      )}
      {intro && <div className="card-intro">{intro}</div>}
      {children}
    </section>
  );
}

export function Field({
  label, value, onChange, type = "text", options, textarea, disabled, hint, suffix, autoFocus,
  name, placeholder, onKeyDown, min, max, rows,
}: {
  label: string;
  value: string | number;
  onChange?: (v: string) => void;
  type?: string;
  options?: { value: string; label: string }[];
  textarea?: boolean;
  disabled?: boolean;
  hint?: string;
  suffix?: ReactNode;
  autoFocus?: boolean;
  name?: string;
  placeholder?: string;
  onKeyDown?: React.KeyboardEventHandler;
  min?: number;
  max?: number;
  rows?: number;
}) {
  const [focused, setFocused] = useState(false);
  const filled = value !== "" && value !== undefined && value !== null;
  const common = {
    value: value as any,
    disabled,
    name,
    placeholder: focused ? placeholder : undefined,
    onChange: (e: React.ChangeEvent<HTMLInputElement | HTMLSelectElement | HTMLTextAreaElement>) =>
      onChange?.(e.target.value),
    onFocus: () => setFocused(true),
    onBlur: () => setFocused(false),
    onKeyDown,
  };
  return (
    <div className={"field " + (focused ? "focused " : "") + (filled || options ? "filled " : "")}>
      {options ? (
        <select {...common}>
          {options.map((o) => <option key={o.value} value={o.value}>{o.label}</option>)}
        </select>
      ) : textarea ? (
        <textarea {...common} rows={rows} />
      ) : (
        <input {...common} type={type} autoFocus={autoFocus} min={min} max={max} />
      )}
      <label>{label}</label>
      {hint && <div className="hint">{hint}</div>}
      {suffix && <div className="suffix">{suffix}</div>}
    </div>
  );
}

export function Toggle({ checked, onChange, label, disabled }: {
  checked: boolean; onChange: (v: boolean) => void; label?: ReactNode; disabled?: boolean;
}) {
  return (
    <label className="toggle" style={disabled ? { opacity: .5 } : undefined}>
      <input type="checkbox" checked={checked} disabled={disabled} onChange={(e) => onChange(e.target.checked)} />
      <span className="track" />
      {label && <span>{label}</span>}
    </label>
  );
}

export function PageTabs({ items }: { items: { key: string; label: string; icon?: string; to: string; disabled?: boolean }[] }) {
  const { pathname } = useLocation();
  const navRef = useRef<HTMLElement>(null);

  // Keep the selected tab visible when a page remounts.  Without this the
  // horizontal tab strip starts at scrollLeft=0 after every navigation.
  useEffect(() => {
    const nav = navRef.current;
    const active = nav?.querySelector<HTMLElement>(".page-tab.active");
    if (!nav || !active) return;
    const left = active.offsetLeft;
    const right = left + active.offsetWidth;
    if (left < nav.scrollLeft || right > nav.scrollLeft + nav.clientWidth) {
      nav.scrollTo({ left: Math.max(0, left - (nav.clientWidth - active.offsetWidth) / 2), behavior: "smooth" });
    }
  }, [pathname]);

  return (
    <nav className="page-tabs" ref={navRef}>
      {items.map((t) => t.disabled ? (
        <span key={t.key} className="page-tab disabled">{t.icon && <Icon name={t.icon} />}{t.label}</span>
      ) : (
        <Link key={t.key} to={t.to} aria-current={isActive(t.to, pathname) ? "page" : undefined}
          className={"page-tab" + (isActive(t.to, pathname) ? " active" : "")}>
          {t.icon && <Icon name={t.icon} />}
          {t.label}
        </Link>
      ))}
    </nav>
  );
}

function isActive(to: string, pathname: string) {
  const path = pathname.replace(/\/$/, "");
  const target = to.replace(/\/$/, "");
  if (target === "/" || target === "/dashboard") return path === "/" || path === "/dashboard";
  return path === target;
}

export function InnerTabs({ value, onChange, items }: {
  value: string; onChange: (v: string) => void; items: { key: string; label: string; icon?: string }[];
}) {
  return (
    <div className="tabs">
      {items.map((t) => (
        <button key={t.key} className={"tab" + (value === t.key ? " active" : "")} onClick={() => onChange(t.key)}>
          {t.icon && <Icon name={t.icon} style={{ fontSize: 18, verticalAlign: "middle", marginRight: 6 }} />}
          {t.label}
        </button>
      ))}
    </div>
  );
}

export function Dialog({ title, subtitle, children, actions, onClose, wide, small, bodyStyle }: {
  title?: ReactNode; subtitle?: ReactNode; children: ReactNode; actions?: ReactNode;
  onClose: () => void; wide?: boolean; small?: boolean; bodyStyle?: React.CSSProperties;
}) {
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => { if (e.key === "Escape") onClose(); };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, [onClose]);
  return (
    <div className="overlay" onMouseDown={(e) => { if (e.target === e.currentTarget) onClose(); }}>
      <div className={"dialog " + (wide ? "wide " : "") + (small ? "small " : "")} role="dialog" aria-modal>
        <div className="dialog-head">
          <div className="dialog-heading">
            {title && <div className="dialog-title">{title}</div>}
            {subtitle && <div className="dialog-subtitle">{subtitle}</div>}
          </div>
          <button className="icon-button dialog-close" onClick={onClose} aria-label="Close"><Icon name="close" /></button>
        </div>
        <div className="dialog-body" style={bodyStyle}>{children}</div>
        {actions && <div className="dialog-actions">{actions}</div>}
      </div>
    </div>
  );
}

type Snack = { message: string; error?: boolean };
const SnackCtx = createContext<(msg: string, error?: boolean) => void>(() => {});
export function useSnack() { return useContext(SnackCtx); }

export function SnackbarProvider({ children }: { children: ReactNode }) {
  const [snack, setSnack] = useState<Snack | null>(null);
  const timer = useRef<number | undefined>(undefined);
  const show = (message: string, error?: boolean) => {
    setSnack({ message, error });
    window.clearTimeout(timer.current);
    timer.current = window.setTimeout(() => setSnack(null), 3800);
  };
  return (
    <SnackCtx.Provider value={show}>
      {children}
      {snack && <div className={"snackbar" + (snack.error ? " error" : "")}>{snack.message}</div>}
    </SnackCtx.Provider>
  );
}

export function Empty({ children }: { children: ReactNode }) {
  return <div className="empty">{children}</div>;
}

export function Paginator({ page, pageSize, total, onPage, onPageSize }: {
  page: number; pageSize: number; total: number;
  onPage: (p: number) => void; onPageSize: (n: number) => void;
}) {
  const pages = Math.max(1, Math.ceil(total / pageSize));
  const start = total === 0 ? 0 : page * pageSize + 1;
  const end = Math.min(total, (page + 1) * pageSize);
  return (
    <div className="paginator">
      <span>Items per page:</span>
      <select value={pageSize} onChange={(e) => onPageSize(Number(e.target.value))}>
        {[10, 25, 50, 100].map((n) => <option key={n} value={n}>{n}</option>)}
      </select>
      <span>{start} - {end} of {total}</span>
      <button className="pbtn" disabled={page <= 0} onClick={() => onPage(0)}><Icon name="first_page" /></button>
      <button className="pbtn" disabled={page <= 0} onClick={() => onPage(page - 1)}><Icon name="chevron_left" /></button>
      <button className="pbtn" disabled={page + 1 >= pages} onClick={() => onPage(page + 1)}><Icon name="chevron_right" /></button>
      <button className="pbtn" disabled={page + 1 >= pages} onClick={() => onPage(pages - 1)}><Icon name="last_page" /></button>
    </div>
  );
}

export function DoughnutChart({ labels, values, colors, cutout = "62%" }: {
  labels: string[]; values: number[]; colors: string[]; cutout?: string;
}) {
  return (
    <Doughnut
      data={{ labels, datasets: [{ data: values, backgroundColor: colors, borderWidth: 0 }] }}
      options={{
        responsive: true, maintainAspectRatio: false, cutout,
        plugins: { legend: { display: false }, tooltip: { enabled: true } },
      }}
    />
  );
}

export function BarChart({ labels, values, color = "#1e88e5", horizontal }: {
  labels: string[]; values: number[]; color?: string; horizontal?: boolean;
}) {
  return (
    <Bar
      data={{ labels, datasets: [{ data: values, backgroundColor: color, borderRadius: 2, barPercentage: .62 }] }}
      options={{
        responsive: true, maintainAspectRatio: false, indexAxis: horizontal ? "y" : "x",
        plugins: { legend: { display: false } },
        scales: {
          x: { grid: { display: false }, ticks: { font: { size: 11 } } },
          y: { beginAtZero: true, grid: { color: "rgba(128,128,128,.16)" }, ticks: { precision: 0, font: { size: 11 } } },
        },
      }}
    />
  );
}

export function Spinner() { return <div className="center" style={{ padding: 40 }}><div className="spinner" /></div>; }

export function useInterval(fn: () => void, ms: number, deps: any[] = []) {
  useEffect(() => {
    const id = window.setInterval(fn, ms);
    return () => window.clearInterval(id);
  }, deps);
}

export function formatUptime(seconds: number) {
  const d = Math.floor(seconds / 86400);
  const h = Math.floor((seconds % 86400) / 3600);
  const m = Math.floor((seconds % 3600) / 60);
  if (d) return `${d}d ${h}h`;
  if (h) return `${h}h ${m}m`;
  return `${m}m`;
}

export function timeAgo(ts?: number) {
  if (!ts) return "";
  const s = Math.max(0, Math.floor(Date.now() / 1000 - ts));
  if (s < 60) return `${s}s ago`;
  if (s < 3600) return `${Math.floor(s / 60)}m ago`;
  if (s < 86400) return `${Math.floor(s / 3600)}h ago`;
  return `${Math.floor(s / 86400)}d ago`;
}
