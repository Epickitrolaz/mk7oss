import { useEffect, useRef, useState } from "react";
import { api, del, get, post, put } from "../api";
import { Card, Empty, Icon, PageTabs, InnerTabs, useSnack } from "../components";

type Module = {
  name: string; title?: string; description?: string; author?: string; version?: string;
  favourite?: boolean; moduleName?: string; missing?: boolean;
};

export function ModulesPage({ tab: initialTab = "installed" }: { tab?: "installed" | "modules" | "packages" | "develop" }) {
  const snack = useSnack();
  const [tab, setTab] = useState<"installed" | "modules" | "packages" | "develop">(initialTab);
  useEffect(() => { setTab(initialTab); }, [initialTab]);
  const [installed, setInstalled] = useState<Module[]>([]);
  const [available, setAvailable] = useState<any[]>([]);
  const [packages, setPackages] = useState<any[]>([]);
  const [installedPkgs, setInstalledPkgs] = useState<any[]>([]);
  const [pkgTab, setPkgTab] = useState<"installed" | "available">("installed");
  const file = useRef<HTMLInputElement>(null);

  const load = async () => {
    try { const r = await get<Module[] | null>("/api/modules"); setInstalled(Array.isArray(r) ? r : []); } catch { /* ignore */ }
    try { const r = await get<any[] | null>("/api/modules/packages/installed"); setInstalledPkgs(Array.isArray(r) ? r : []); } catch { /* ignore */ }
    try { const r = await get<any[] | null>("/api/modules/packages/available"); setPackages(Array.isArray(r) ? r : []); } catch { /* ignore */ }
    try { const r = await get<any[] | null>("/api/modules/available"); setAvailable(Array.isArray(r) ? r : []); } catch { setAvailable([]); }
  };
  useEffect(() => { document.title = "WiFi Pineapple"; load(); }, []);

  const upload = async () => {
    const f = file.current?.files?.[0];
    if (!f) { snack("Choose a module archive", true); return; }
    const fd = new FormData();
    fd.append("module", f, f.name);
    try { await api("/api/modules/sideload/tar", { method: "PUT", body: fd }); snack("Module installed"); load(); }
    catch (e: any) { snack(e.message, true); }
  };
  const installPkg = async (name: string) => {
    try { await post("/api/modules/packages/install", { name }); snack("Installing " + name); }
    catch (e: any) { snack(e.message, true); }
  };
  const removePkg = async (name: string) => {
    try { await del("/api/modules/packages/remove", { name }); snack("Removing " + name); load(); }
    catch (e: any) { snack(e.message, true); }
  };
  const removeModule = async (name: string) => {
    if (!window.confirm(`Delete module ${name}?`)) return;
    try { await del(`/api/modules/${encodeURIComponent(name)}`); snack("Module deleted"); load(); }
    catch (e: any) { snack(e.message, true); }
  };

  return (
    <div className="page">
      <PageTabs items={[
        { key: "installed", label: "Installed", icon: "extension", to: "/modules" },
        { key: "modules", label: "Modules", icon: "apps", to: "/modules/available" },
        { key: "packages", label: "Packages", icon: "inventory_2", to: "/modules/packages" },
        { key: "develop", label: "Develop", icon: "build", to: "/modules/develop" },
      ]} />
      {tab === "installed" && (
        installed.length === 0 ? (
          <div className="empty" style={{ paddingTop: 40 }}>
            No modules installed.<br /><br />
            Get modules from the 'Modules' tab.
          </div>
        ) : (
          <div className="grid grid-3">
            {installed.map((m) => (
              <Card key={m.name}>
                <div className="row between">
                  <div className="row">
                    <Icon name="extension" style={{ fontSize: 32, color: "var(--primary)" }} />
                    <div><b>{m.title || m.name}</b><div className="muted small">v{m.version}</div></div>
                  </div>
                  <button className="icon-button small" onClick={() => removeModule(m.name)}><Icon name="delete" /></button>
                </div>
                <p className="muted small">{m.description}</p>
              </Card>
            ))}
          </div>
        )
      )}
      {tab === "modules" && (
        available.length === 0
          ? <Empty>No modules are available. The device must be online to browse the module repository.</Empty>
          : <div className="grid grid-3">{available.map((m) => (
            <Card key={m.name}><b>{m.title || m.name}</b><div className="muted small">{m.description}</div></Card>
          ))}</div>
      )}
      {tab === "packages" && (
        <Card>
          <InnerTabs value={pkgTab} onChange={(v) => setPkgTab(v as any)} items={[
            { key: "installed", label: "Installed" }, { key: "available", label: "Available" },
          ]} />
          <div className="table-wrap">
            <table className="mat">
              <thead><tr><th>Package</th><th>Version</th><th></th></tr></thead>
              <tbody>
                {(pkgTab === "installed" ? installedPkgs : packages).length === 0
                  ? <tr className="empty-row"><td colSpan={3}>No packages</td></tr>
                  : (pkgTab === "installed" ? installedPkgs : packages).map((p) => (
                    <tr key={p.name}><td className="monospace">{p.name}</td><td>{p.version}</td>
                      <td className="right">{pkgTab === "installed"
                        ? <button className="btn btn-small btn-danger" onClick={() => removePkg(p.name)}>Remove</button>
                        : <button className="btn btn-small" onClick={() => installPkg(p.name)}>Install</button>}</td></tr>
                  ))}
              </tbody>
            </table>
          </div>
        </Card>
      )}
      {tab === "develop" && (
        <Card title="Sideload a module">
          <p className="muted">Upload a module tar.gz built with the Hak5 module SDK. Modules are installed into
            <span className="monospace"> /pineapple/ui/modules</span> and started automatically.</p>
          <input ref={file} type="file" accept=".tar,.gz,.tgz" />
          <div className="row end" style={{ marginTop: 12 }}><button className="btn btn-primary" onClick={upload}>Install</button></div>
        </Card>
      )}
    </div>
  );
}
