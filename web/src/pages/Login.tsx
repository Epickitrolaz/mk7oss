import { useEffect, useState } from "react";
import { useNavigate } from "react-router-dom";
import { useAuth } from "../auth";
import { useTheme } from "../theme";
import { Field, Logo } from "../components";

export function LoginPage() {
  const { login, authed } = useAuth();
  const { theme } = useTheme();
  const navigate = useNavigate();
  const [user, setUser] = useState("root");
  const [pass, setPass] = useState("");
  const [error, setError] = useState("");
  const [busy, setBusy] = useState(false);

  useEffect(() => { document.title = "WiFi Pineapple"; }, []);
  useEffect(() => { if (authed) navigate("/dashboard", { replace: true }); }, [authed]);

  const submit = async (e: React.FormEvent) => {
    e.preventDefault();
    setError("");
    setBusy(true);
    try {
      await login(user, pass);
      navigate("/dashboard", { replace: true });
    } catch (err: any) {
      setError(err.message || "Invalid Credentials");
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="login-screen">
      <div className="login-backdrop" aria-hidden>
        <div className="faux-toolbar">
          <div className="faux-logo" />
          <div><div className="faux-title">WiFi Pineapple</div><div className="faux-sub">Version 2.1.3 (MK7OSS)</div></div>
          <div className="grow" />
          {[0, 1, 2, 3].map((i) => <div key={i} className="faux-icon" />)}
        </div>
        <div className="faux-side">
          {["dashboard", "work", "wifi", "visibility", "description", "extension"].map((n) => (
            <span key={n} className="material-icons">{n}</span>
          ))}
        </div>
        <div className="faux-content">
          <div className="grid grid-4">
            {[0, 1, 2, 3].map((i) => (
              <div key={i} className="card" style={{ height: 100 }}>
                <div style={{ height: 10, width: "55%", background: "#bbb", borderRadius: 2 }} />
                <div style={{ height: 22, width: "35%", background: "#333", borderRadius: 2, marginTop: 18 }} />
              </div>
            ))}
          </div>
          <div className="dash-grid" style={{ marginTop: 16 }}>
            <div className="stack">
              <div className="card" style={{ height: 170 }} />
              <div className="card" style={{ height: 110 }} />
            </div>
            <div className="stack">
              <div className="card" style={{ height: 190 }} />
              <div className="card" style={{ height: 240 }}>
                <div style={{ width: 150, height: 150, borderRadius: "50%", border: "26px solid #43a047", margin: "10px auto" }} />
              </div>
            </div>
          </div>
        </div>
      </div>
      <form className="login-card" onSubmit={submit}>
        <h1>WiFi Pineapple</h1>
        <div className="login-logo">
          <Logo size={150} variant={theme === "dark" ? "white" : "black"} />
        </div>
        <div style={{ marginTop: 10 }}>
          <Field label="Username" value={user} onChange={setUser} name="username" />
          <Field label="Password" value={pass} onChange={setPass} type="password" name="password" />
        </div>
        {error && <div className="small" style={{ color: "var(--warn)", marginTop: 4 }}>{error}</div>}
        <div className="login-actions">
          <button className="btn btn-primary" type="submit" disabled={busy}>
            {busy ? "Signing in…" : "Login"}
          </button>
        </div>
      </form>
    </div>
  );
}
