export type Json = any;

const TOKEN_KEY = "mk7oss_token";

/** API root relative to wherever the UI is mounted (/, /pineapple/, ...). */
export function apiUrl(path: string): string {
  const base = new URL(".", window.location.href).pathname.replace(/\/$/, "");
  return base + path;
}

export function getToken(): string {
  return localStorage.getItem(TOKEN_KEY) || "";
}
export function setToken(token: string) {
  if (token) localStorage.setItem(TOKEN_KEY, token);
  else localStorage.removeItem(TOKEN_KEY);
}

export class ApiError extends Error {
  status: number;
  constructor(status: number, message: string) {
    super(message);
    this.status = status;
  }
}

export async function api<T = Json>(path: string, opts: RequestInit = {}): Promise<T> {
  const headers = new Headers(opts.headers || {});
  const token = getToken();
  if (token) headers.set("Authorization", "Bearer " + token);
  if (opts.body !== undefined && !(opts.body instanceof FormData)) {
    headers.set("Content-Type", "application/json");
    opts.body = JSON.stringify(opts.body);
  }
  const res = await fetch(apiUrl(path), { ...opts, headers });
  if (res.status === 401) {
    setToken("");
    window.dispatchEvent(new Event("mk7:unauthorized"));
    throw new ApiError(401, "Unauthorized");
  }
  const ct = res.headers.get("content-type") || "";
  const data = ct.includes("json") ? await res.json().catch(() => null) : await res.text();
  if (!res.ok) {
    const msg = data && typeof data === "object" && data.error ? data.error : (typeof data === "string" ? data : res.statusText);
    throw new ApiError(res.status, msg || "Request failed");
  }
  return data as T;
}

export const get = <T = Json>(p: string) => api<T>(p);
export const post = <T = Json>(p: string, body?: Json) => api<T>(p, { method: "POST", body });
export const put = <T = Json>(p: string, body?: Json) => api<T>(p, { method: "PUT", body });
export const del = <T = Json>(p: string, body?: Json) => api<T>(p, { method: "DELETE", body });

export function b64encode(s: string): string {
  return btoa(unescape(encodeURIComponent(s)));
}
