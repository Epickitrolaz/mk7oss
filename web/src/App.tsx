import { Navigate, Route, Routes, useLocation } from "react-router-dom";
import { useAuth } from "./auth";
import { Layout } from "./layout";
import { LoginPage } from "./pages/Login";
import { SetupPage } from "./pages/Setup";
import { DashboardPage } from "./pages/Dashboard";
import { CampaignsPage } from "./pages/Campaigns";
import { LoggingPage } from "./pages/Logging";
import { ModulesPage } from "./pages/Modules";
import { ReconPage } from "./pages/Recon";
import {
  EnterprisePage, EvilWpaPage, FilteringPage, ImpersonationPage, OpenApPage,
  PineApClientsPage, PineApHome,
} from "./pages/pineap/PineAp";
import {
  SettingsAdvancedPage, SettingsGeneralPage, SettingsHelpPage, SettingsLedPage,
  SettingsNetworkingPage, SettingsWifiPage,
} from "./pages/settings/Settings";
import { Spinner } from "./components";

function Guard({ children }: { children: React.ReactNode }) {
  const { ready, authed, setupRequired } = useAuth();
  const loc = useLocation();
  if (!ready) return <div className="center" style={{ minHeight: "100vh" }}><Spinner /></div>;
  if (setupRequired) return <Navigate to="/setup" replace />;
  if (!authed) return <Navigate to="/login" replace state={{ from: loc }} />;
  return <>{children}</>;
}

function NotFound() {
  return (
    <div className="page">
      <div className="center" style={{ paddingTop: 80, color: "var(--text-2)" }}>
        <div>Entropy bunny couldn't find that…</div>
        <pre className="monospace" style={{ marginTop: 24, background: "transparent", color: "var(--text-3)" }}>{String.raw`
   (\_/)
   (='.'=)
   (")_(")
`}</pre>
      </div>
    </div>
  );
}

export function App() {
  return (
    <Routes>
      <Route path="/login" element={<LoginPage />} />
      <Route path="/setup" element={<SetupPage />} />
      <Route element={<Guard><Layout /></Guard>}>
        <Route path="/" element={<DashboardPage />} />
        <Route path="/dashboard" element={<DashboardPage />} />
        <Route path="/campaigns" element={<CampaignsPage tab="campaigns" />} />
        <Route path="/campaigns/reports" element={<CampaignsPage tab="reports" />} />
        <Route path="/pineap" element={<PineApHome />} />
        <Route path="/pineap/open" element={<OpenApPage />} />
        <Route path="/pineap/aps" element={<EvilWpaPage />} />
        <Route path="/pineap/enterprise" element={<EnterprisePage />} />
        <Route path="/pineap/impersonation" element={<ImpersonationPage />} />
        <Route path="/pineap/clients" element={<PineApClientsPage />} />
        <Route path="/pineap/filtering" element={<FilteringPage />} />
        <Route path="/recon" element={<ReconPage tab="scanning" />} />
        <Route path="/recon/handshakes" element={<ReconPage tab="handshakes" />} />
        <Route path="/logging" element={<LoggingPage tab="activity" />} />
        <Route path="/logging/system" element={<LoggingPage tab="system" />} />
        <Route path="/modules" element={<ModulesPage tab="installed" />} />
        <Route path="/modules/available" element={<ModulesPage tab="modules" />} />
        <Route path="/modules/packages" element={<ModulesPage tab="packages" />} />
        <Route path="/modules/develop" element={<ModulesPage tab="develop" />} />
        <Route path="/settings" element={<SettingsGeneralPage />} />
        <Route path="/settings/networking" element={<SettingsNetworkingPage />} />
        <Route path="/settings/wifi" element={<SettingsWifiPage />} />
        <Route path="/settings/led" element={<SettingsLedPage />} />
        <Route path="/settings/advanced" element={<SettingsAdvancedPage />} />
        <Route path="/settings/help" element={<SettingsHelpPage />} />
        <Route path="*" element={<NotFound />} />
      </Route>
    </Routes>
  );
}
