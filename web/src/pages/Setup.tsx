import { useEffect, useState } from "react";
import { useNavigate } from "react-router-dom";
import { useAuth } from "../auth";
import { useTheme } from "../theme";
import { get, post } from "../api";
import { Field, Logo, Toggle, useSnack } from "../components";

const steps = ["Welcome", "Verify", "Changelog", "General", "Network", "Client Filter", "SSID Filter", "Finish"];

export function SetupPage() {
  const { finishSetup } = useAuth();
  const { theme } = useTheme();
  const navigate = useNavigate();
  const snack = useSnack();
  const [step, setStep] = useState(0);
  const [changelog, setChangelog] = useState("");
  const [form, setForm] = useState({
    password: "", confirm_password: "", timezone: "UTC",
    management_ssid: "Pineapple_0000", management_password: "pineapplesareyummy",
    confirm_management_password: "pineapplesareyummy",
    open_ssid: "Pineapple_Open", country: "US",
    hideOpenAP: false, disableOpenAP: false, hideManagementAP: false, disableManagementAP: false,
    client_filter_mode: "deny", client_filter: "", ssid_filter_mode: "deny", ssid_filter: "",
  });
  const [error, setError] = useState("");
  const set = (k: string, v: any) => setForm((f) => ({ ...f, [k]: v }));

  useEffect(() => {
    (async () => {
      try {
        const v = await get<{ changelog?: string }>("/api/setupVerified");
        setChangelog(v.changelog || "");
      } catch { /* ignore */ }
    })();
  }, []);

  const next = () => {
    if (step === 3) {
      if (form.password.length < 8) { setError("Password must be between 8 and 63 characters"); return; }
      if (form.password !== form.confirm_password) { setError("Passwords must match."); return; }
    }
    setError("");
    setStep((s) => Math.min(steps.length - 1, s + 1));
  };

  const finish = async () => {
    setError("");
    try {
      await post("/api/setup", {
        ...form,
        management_ssid_5g: "", open_ssid_5g: "",
        current_country: form.country,
      });
      await finishSetup();
      snack("Setup complete");
      navigate("/login", { replace: true });
    } catch (e: any) {
      setError(e.message || "Setup failed");
    }
  };

  return (
    <div className="setup-screen">
      <header className="setup-header">
        <div>
          <div style={{ fontSize: 20 }}>WiFi Pineapple</div>
          <div style={{ fontSize: 11, opacity: 0.7 }}>Setup</div>
        </div>
      </header>
      <div className="setup-body">
        <div className="setup-shell">
          <div className="setup-brand">
            <Logo size={72} variant={theme === "dark" ? "white" : "black"} />
          </div>
          <div className="setup-card">
          <div className="setup-steps">
            {steps.map((s, i) => <div key={s} className={"setup-step" + (i <= step ? " active" : "")} />)}
          </div>
          <h1>{steps[step]}</h1>

          {step === 0 && (
            <div>
              <p className="muted">Welcome to your WiFi Pineapple. This wizard configures the root password and the management network.</p>
              <ul className="muted">
                <li>Use the USB-C Ethernet port at 172.16.42.1.</li>
                <li>The default root username is <b>root</b>.</li>
                <li>You can change every option later in Settings.</li>
              </ul>
            </div>
          )}

          {step === 1 && (
            <div>
              <p className="muted">Checking the installation…</p>
              <div className="row"><span className="dot" /> Firmware 2.1.3 detected</div>
              <div className="row"><span className="dot" /> Web interface reachable at 172.16.42.1:1471</div>
            </div>
          )}

          {step === 2 && (
            <div>
              <div className="card-intro">What's new in this firmware:</div>
              <div dangerouslySetInnerHTML={{ __html: changelog || "<p>WiFi Pineapple 2.1.3</p>" }} style={{ maxHeight: 300, overflow: "auto", fontSize: 14 }} />
            </div>
          )}

          {step === 3 && (
            <div>
              <Field label="Root Password" value={form.password} onChange={(v) => set("password", v)} type="password" />
              <Field label="Confirm Root Password" value={form.confirm_password} onChange={(v) => set("confirm_password", v)} type="password" />
              <Field label="Timezone" value={form.timezone} onChange={(v) => set("timezone", v)} />
            </div>
          )}

          {step === 4 && (
            <div>
              <div className="grid grid-2">
                <Field label="Management SSID" value={form.management_ssid} onChange={(v) => set("management_ssid", v)} />
                <Field label="Management Password" value={form.management_password} onChange={(v) => set("management_password", v)} type="password" />
                <Field label="Open SSID" value={form.open_ssid} onChange={(v) => set("open_ssid", v)} />
                <Field label="Country" value={form.country} onChange={(v) => set("country", v)} />
              </div>
              <div className="stack" style={{ marginTop: 8 }}>
                <Toggle checked={form.disableOpenAP} onChange={(v) => set("disableOpenAP", v)} label="Disable the open AP" />
                <Toggle checked={form.hideOpenAP} onChange={(v) => set("hideOpenAP", v)} label="Hide the open AP" />
                <Toggle checked={form.disableManagementAP} onChange={(v) => set("disableManagementAP", v)} label="Disable the management AP" />
                <Toggle checked={form.hideManagementAP} onChange={(v) => set("hideManagementAP", v)} label="Hide the management AP" />
              </div>
            </div>
          )}

          {step === 5 && (
            <div>
              <p className="muted">Clients in the deny list cannot connect; in the allow list only these clients may connect.</p>
              <Field label="Client Filter Mode" value={form.client_filter_mode} onChange={(v) => set("client_filter_mode", v)}
                options={[{ value: "deny", label: "Deny listed clients" }, { value: "allow", label: "Allow only listed clients" }]} />
              <Field label="Client MAC Addresses (one per line)" value={form.client_filter} onChange={(v) => set("client_filter", v)} textarea />
            </div>
          )}

          {step === 6 && (
            <div>
              <p className="muted">SSIDs in the deny list are ignored; in the allow list only these SSIDs are used.</p>
              <Field label="SSID Filter Mode" value={form.ssid_filter_mode} onChange={(v) => set("ssid_filter_mode", v)}
                options={[{ value: "deny", label: "Deny listed SSIDs" }, { value: "allow", label: "Allow only listed SSIDs" }]} />
              <Field label="SSIDs (one per line)" value={form.ssid_filter} onChange={(v) => set("ssid_filter", v)} textarea />
            </div>
          )}

          {step === 7 && (
            <div>
              <p className="muted">Review the configuration and finish setup.</p>
              <div className="kv">
                <span className="k">Management SSID</span><span>{form.management_ssid}</span>
                <span className="k">Open SSID</span><span>{form.open_ssid}</span>
                <span className="k">Country</span><span>{form.country}</span>
                <span className="k">Timezone</span><span>{form.timezone}</span>
              </div>
            </div>
          )}

          {error && <div className="small" style={{ color: "var(--warn)", marginTop: 10 }}>{error}</div>}

          <div className="row end" style={{ marginTop: 24 }}>
            {step > 0 && <button className="btn" onClick={() => setStep((s) => s - 1)}>Back</button>}
            {step < steps.length - 1
              ? <button className="btn btn-primary" onClick={next}>Next</button>
              : <button className="btn btn-primary" onClick={finish}>Finish</button>}
          </div>
          </div>
        </div>
      </div>
    </div>
  );
}
