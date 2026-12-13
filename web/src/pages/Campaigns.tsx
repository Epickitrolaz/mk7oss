import { useEffect, useState } from "react";
import { apiUrl, del, get, post, put } from "../api";
import { Card, Dialog, Empty, Field, Icon, PageTabs, useSnack } from "../components";

type Campaign = { name: string; enabled: boolean; description?: string; ssid?: string };

export function CampaignsPage({ tab: initialTab = "campaigns" }: { tab?: "campaigns" | "reports" }) {
  const snack = useSnack();
  const [tab, setTab] = useState<"campaigns" | "reports">(initialTab);
  useEffect(() => { setTab(initialTab); }, [initialTab]);
  const [campaigns, setCampaigns] = useState<Campaign[]>([]);
  const [reports, setReports] = useState<any[]>([]);
  const [showNew, setShowNew] = useState(false);
  const [form, setForm] = useState({ name: "", ssid: "", description: "" });

  const load = async () => {
    try {
      const r = await get<{ campaigns: Campaign[] | null }>("/api/campaigns");
      setCampaigns(Array.isArray(r.campaigns) ? r.campaigns : []);
    } catch { /* ignore */ }
    try {
      const r = await get<any[] | null>("/api/campaigns/reports");
      setReports(Array.isArray(r) ? r : []);
    } catch { /* ignore */ }
  };
  useEffect(() => { document.title = "WiFi Pineapple"; load(); }, []);

  const create = async () => {
    if (!form.name.trim()) { snack("Campaign name is required", true); return; }
    try {
      await put("/api/campaigns/create", { name: form.name, ssid: form.ssid, description: form.description });
      snack("Campaign created");
      setShowNew(false);
      setForm({ name: "", ssid: "", description: "" });
      load();
    } catch (e: any) { snack(e.message, true); }
  };
  const setEnabled = async (c: Campaign, enabled: boolean) => {
    try {
      if (enabled) await put(`/api/campaigns/${encodeURIComponent(c.name)}/enable`, null);
      else await del(`/api/campaigns/${encodeURIComponent(c.name)}/disable`);
      snack(enabled ? "Campaign enabled" : "Campaign disabled");
      load();
    } catch (e: any) { snack(e.message, true); }
  };
  const remove = async (c: Campaign) => {
    if (!window.confirm(`Delete campaign "${c.name}"?`)) return;
    try { await del(`/api/campaigns/${encodeURIComponent(c.name)}`); snack("Campaign deleted"); load(); }
    catch (e: any) { snack(e.message, true); }
  };
  const clearReports = async () => {
    if (!window.confirm("Delete all campaign reports?")) return;
    try { await del("/api/campaigns/reports"); snack("Reports deleted"); load(); }
    catch (e: any) { snack(e.message, true); }
  };

  return (
    <div className="page">
      <PageTabs items={[
        { key: "campaigns", label: "Campaigns", icon: "work", to: "/campaigns" },
        { key: "reports", label: "Reports", icon: "description", to: "/campaigns/reports" },
      ]} />
      {tab === "campaigns" ? (
        <>
          <Card title={`Campaigns ${" "}`} actions={<Icon name="help_outline" style={{ color: "var(--text-2)", fontSize: 20 }} />}>
            {campaigns.length === 0 ? (
              <Empty>There are no campaigns available. <a href="#" onClick={(e) => { e.preventDefault(); setShowNew(true); }}>Try creating a campaign.</a></Empty>
            ) : (
              <div className="table-wrap">
                <table className="mat">
                  <thead><tr><th>Name</th><th>SSID</th><th>Status</th><th></th></tr></thead>
                  <tbody>
                    {campaigns.map((c) => (
                      <tr key={c.name}>
                        <td>{c.name}</td>
                        <td>{c.ssid || "—"}</td>
                        <td>
                          <button className="btn btn-small" onClick={() => setEnabled(c, !c.enabled)}>
                            {c.enabled ? "Disable" : "Enable"}
                          </button>
                          <span className={"pill " + (c.enabled ? "green" : "")} style={{ marginLeft: 8 }}>{c.enabled ? "Enabled" : "Disabled"}</span>
                        </td>
                        <td className="right"><button className="icon-button" onClick={() => remove(c)}><Icon name="delete" /></button></td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            )}
          </Card>
          <button className="fab" onClick={() => setShowNew(true)} aria-label="New campaign"><Icon name="add" /></button>
        </>
      ) : (
        <Card title="Reports" actions={<button className="btn btn-small btn-danger" onClick={clearReports}>Delete all</button>}>
          {reports.length === 0 ? <Empty>No reports available.</Empty> : (
            <table className="mat">
              <thead><tr><th>Name</th><th>Size</th><th></th></tr></thead>
              <tbody>
                {reports.map((r) => (
                  <tr key={r.name}><td>{r.name}</td><td>{r.size}</td>
                    <td className="right"><a className="icon-button" href={apiUrl(`/api/campaigns/reports/${encodeURIComponent(r.name)}`)} download><Icon name="file_download" /></a></td></tr>
                ))}
              </tbody>
            </table>
          )}
        </Card>
      )}

      {showNew && (
        <Dialog title="New Campaign" onClose={() => setShowNew(false)}
          actions={<>
            <button className="btn" onClick={() => setShowNew(false)}>Cancel</button>
            <button className="btn btn-primary" onClick={create}>Create</button>
          </>}>
          <Field label="Campaign Name" value={form.name} onChange={(v) => setForm({ ...form, name: v })} />
          <Field label="SSID (optional)" value={form.ssid} onChange={(v) => setForm({ ...form, ssid: v })} />
          <Field label="Description" value={form.description} onChange={(v) => setForm({ ...form, description: v })} />
        </Dialog>
      )}
    </div>
  );
}
