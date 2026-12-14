import { createContext, useContext, useEffect, useMemo, useState, type ReactNode } from "react";
import { Chart as ChartJS } from "chart.js";
import { get, put } from "./api";

export type Theme = "light" | "dark";

type ThemeState = {
  theme: Theme;
  setTheme: (theme: Theme) => Promise<void>;
  toggleTheme: () => Promise<void>;
};

const Ctx = createContext<ThemeState | null>(null);

function applyTheme(theme: Theme) {
  const root = document.documentElement;
  root.dataset.theme = theme;
  root.style.colorScheme = theme;
  ChartJS.defaults.color = theme === "dark" ? "rgba(255,255,255,.62)" : "rgba(0,0,0,.54)";
}

export function ThemeProvider({ children }: { children: ReactNode }) {
  const [theme, setThemeState] = useState<Theme | null>(null);

  useEffect(() => {
    let alive = true;
    get<{ theme?: string }>("/api/settings/ui/theme")
      .then((r) => {
        const next: Theme = r?.theme === "dark" ? "dark" : "light";
        applyTheme(next);
        if (alive) setThemeState(next);
      })
      .catch(() => {
        applyTheme("light");
        if (alive) setThemeState("light");
      });
    return () => { alive = false; };
  }, []);

  const setTheme = async (next: Theme) => {
    const previous = theme ?? "light";
    applyTheme(next);
    setThemeState(next);
    try {
      await put("/api/settings/ui/theme", { theme: next });
    } catch (e) {
      applyTheme(previous);
      setThemeState(previous);
      throw e;
    }
  };

  const value = useMemo<ThemeState>(() => ({
    theme: theme ?? "light",
    setTheme,
    toggleTheme: () => setTheme((theme ?? "light") === "dark" ? "light" : "dark"),
  }), [theme]);

  // Do not paint the app before we know the device preference, otherwise a
  // dark-mode device flashes a light login screen on every load.
  if (!theme) return <div className="theme-boot" aria-hidden />;

  return <Ctx.Provider value={value}>{children}</Ctx.Provider>;
}

export function useTheme() {
  const v = useContext(Ctx);
  if (!v) throw new Error("ThemeProvider missing");
  return v;
}
