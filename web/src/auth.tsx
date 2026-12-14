import { createContext, useContext, useEffect, useMemo, useState, type ReactNode } from "react";
import { getToken, post, setToken, get, ApiError } from "./api";

export type Status = {
  version: string;
  versionString: string;
  uptime: number;
  hostname: string;
  time: number;
  device?: string;
};

type AuthState = {
  ready: boolean;
  setupRequired: boolean;
  authed: boolean;
  status: Status | null;
  login: (user: string, pass: string) => Promise<void>;
  logout: () => Promise<void>;
  finishSetup: () => Promise<void>;
  refreshStatus: () => Promise<void>;
};

const Ctx = createContext<AuthState | null>(null);

function applyAuthCookie(token: string) {
  try {
    const payload = JSON.parse(atob(token.split(".")[0]));
    if (payload.ServerId) {
      document.cookie = `AUTH_${payload.ServerId}=${token};path=/;samesite=strict;max-age=172800`;
    }
  } catch { /* ignore */ }
}

export function AuthProvider({ children }: { children: ReactNode }) {
  const [ready, setReady] = useState(false);
  const [setupRequired, setSetupRequired] = useState(false);
  const [authed, setAuthed] = useState(false);
  const [status, setStatus] = useState<Status | null>(null);

  const refreshStatus = async () => {
    if (getToken()) applyAuthCookie(getToken());
    try {
      const st = await get<Status>("/api/status");
      setStatus(st);
      setAuthed(true);
    } catch {
      setAuthed(false);
      setStatus(null);
    }
  };

  useEffect(() => {
    (async () => {
      try {
        const s = await get<{ required: boolean }>("/api/setupRequired");
        setSetupRequired(!!s.required);
        if (!s.required && getToken()) await refreshStatus();
      } catch {
        /* device still booting */
      } finally {
        setReady(true);
      }
    })();
    const onUnauth = () => { setAuthed(false); setStatus(null); };
    window.addEventListener("mk7:unauthorized", onUnauth);
    return () => window.removeEventListener("mk7:unauthorized", onUnauth);
  }, []);

  const login = async (user: string, pass: string) => {
    const r = await post<{ token: string }>("/api/login", { username: user, password: pass });
    setToken(r.token);
    applyAuthCookie(r.token);
    await refreshStatus();
  };

  const logout = async () => {
    try { await post("/api/logout", {}); } catch { /* ignore */ }
    setToken("");
    setAuthed(false);
    setStatus(null);
  };

  const finishSetup = async () => {
    setSetupRequired(false);
    setAuthed(false);
  };

  const value = useMemo<AuthState>(() => ({
    ready, setupRequired, authed, status, login, logout, finishSetup, refreshStatus,
  }), [ready, setupRequired, authed, status]);

  return <Ctx.Provider value={value}>{children}</Ctx.Provider>;
}

export function useAuth() {
  const v = useContext(Ctx);
  if (!v) throw new Error("AuthProvider missing");
  return v;
}
