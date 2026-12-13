/* mk7oss web UI - dependency free single page app
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
"use strict";

const $ = (sel, root = document) => root.querySelector(sel);
const $$ = (sel, root = document) => Array.from(root.querySelectorAll(sel));
const esc = (v) => String(v == null ? "" : v).replace(/[&<>"']/g,
  (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
const tokenStore = "mk7oss_token";

function token() { return localStorage.getItem(tokenStore) || ""; }
function setToken(t) { t ? localStorage.setItem(tokenStore, t) : localStorage.removeItem(tokenStore); }

async function api(path, opts = {}) {
  const headers = Object.assign({}, opts.headers || {});
  if (token()) headers.Authorization = "Bearer " + token();
  if (opts.body !== undefined && !(opts.body instanceof FormData)) {
    headers["Content-Type"] = "application/json";
    opts.body = JSON.stringify(opts.body);
  }
  const res = await fetch(path, Object.assign({}, opts, { headers }));
  if (res.status === 401) { showLogin(); throw new Error("unauthorized"); }
  const ct = res.headers.get("content-type") || "";
  const data = ct.includes("json") ? await res.json().catch(() => null) : await res.text();
  if (!res.ok) {
    const msg = data && data.error ? data.error : (typeof data === "string" ? data : res.statusText);
    throw new Error(msg || "request failed");
  }
  return data;
}

let toastTimer = null;
function toast(msg, isErr) {
  const el = $("#toast");
  el.textContent = msg;
  el.className = "toast" + (isErr ? " err" : "");
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => el.classList.add("hidden"), 4200);
}

const state = { page: "dashboard", cardsTimer: null, reconTimer: null };

function showLogin() {
  clearInterval(state.cardsTimer);
  clearInterval(state.reconTimer);
  $("#app").classList.add("hidden");
  $("#setup").classList.add("hidden");
  $("#login").classList.remove("hidden");
}

function showApp() {
  $("#login").classList.add("hidden");
  $("#setup").classList.add("hidden");
  $("#app").classList.remove("hidden");
  route();
}

async function boot() {
  try {
    const s = await api("/api/setupRequired");
    if (s.required) {
      $("#login").classList.add("hidden");
      $("#setup").classList.remove("hidden");
      return;
    }
  } catch (e) { /* device may be starting */ }
  if (!token()) { showLogin(); return; }
  try {
    const st = await api("/api/status");
    $("#version").textContent = st.versionString || st.version;
    $("#brand-host").textContent = st.hostname || "mk7";
    showApp();
  } catch (e) { showLogin(); }
}

$("#login-form").addEventListener("submit", async (ev) => {
  ev.preventDefault();
  const f = new FormData(ev.target);
  $("#login-error").textContent = "";
  try {
    const r = await api("/api/login", { method: "POST", body: {
      username: f.get("username"), password: f.get("password") } });
    setToken(r.token);
    const st = await api("/api/status");
    $("#version").textContent = st.versionString || st.version;
    $("#brand-host").textContent = st.hostname || "mk7";
    showApp();
  } catch (e) {
    $("#login-error").textContent = e.message || "Login failed";
  }
});

$("#setup-form").addEventListener("submit", async (ev) => {
  ev.preventDefault();
  const f = new FormData(ev.target);
  $("#setup-error").textContent = "";
  try {
    await api("/api/setup", { method: "POST", body: {
      password: f.get("password"),
      confirm_password: f.get("confirm_password"),
      timezone: f.get("timezone"),
      management_ssid: f.get("management_ssid"),
      management_ssid_5g: "",
      open_ssid: f.get("open_ssid"),
      open_ssid_5g: "",
      management_password: f.get("management_password"),
      confirm_management_password: f.get("management_password"),
      current_country: "US",
      hideOpenAP: false, disableOpenAP: false,
      hideManagementAP: false, disableManagementAP: false,
      client_filter_mode: "deny", ssid_filter_mode: "deny",
      client_filter: "", ssid_filter: ""
    }});
    toast("Setup complete");
    $("#setup").classList.add("hidden");
    $("#login").classList.remove("hidden");
  } catch (e) {
    $("#setup-error").textContent = e.message;
  }
});

$("#logout").addEventListener("click", async () => {
  try { await api("/api/logout", { method: "POST", body: {} }); } catch (e) {}
  setToken("");
  showLogin();
});

const pages = {
  dashboard: { title: "Dashboard", render: renderDashboard },
  recon: { title: "Recon", render: renderRecon },
  pineap: { title: "PineAP", render: renderPineap },
  clients: { title: "Clients", render: renderClients },
  filters: { title: "Filters", render: renderFilters },
  modules: { title: "Modules", render: renderModules },
  settings: { title: "Settings", render: renderSettings },
};

function route() {
  const name = (location.hash.replace(/^#\//, "") || "dashboard").split("/")[0];
  const page = pages[name] || pages.dashboard;
  state.page = name;
  $("#page-title").textContent = page.title;
  $$("#nav a").forEach((a) => a.classList.toggle("active", a.dataset.page === name));
  clearInterval(state.cardsTimer);
  clearInterval(state.reconTimer);
  $("#view").innerHTML = '<div class="empty">Loading…</div>';
  page.render().catch((e) => {
    $("#view").innerHTML = '<div class="panel"><p class="error">' + esc(e.message) + "</p></div>";
  });
}
window.addEventListener("hashchange", route);

/* ---------------- dashboard ---------------- */
async function renderDashboard() {
  const [cards, dev] = await Promise.all([api("/api/dashboard/cards"), api("/api/device")]);
  const ssids = await api("/api/pineap/summary");
  $("#view").innerHTML = `
    <div class="grid">
      <div class="panel"><h2>Clients connected</h2><div class="metric">${esc(cards.clientsConnected || "0")}</div></div>
      <div class="panel"><h2>Previous clients</h2><div class="metric">${esc(cards.previousClients || "0")}</div></div>
      <div class="panel"><h2>SSIDs seen</h2><div class="metric">${esc(cards.ssidsSeen.currentSSIDs || "0")}</div></div>
      <div class="panel"><h2>Recon scans</h2><div class="metric">${esc(cards.reconScansRan || "0")}</div></div>
    </div>
    <div class="split" style="margin-top:16px">
      <div class="panel">
        <h2>System</h2>
        <div class="kv">
          <span>Device</span><span>${esc(dev.device)}</span>
          <span>CPU</span><span>${esc(cards.systemStatus.cpuUsage)}</span>
          <span>Memory</span><span>${esc(cards.systemStatus.memoryUsage)}</span>
          <span>Root disk</span><span>${esc(cards.diskUsage.rootUsage)}</span>
          <span>Karma</span><span>${esc(ssids.karmaNetwork)}</span>
          <span>Open AP</span><span>${ssids.openVisible ? "visible" : "hidden"}</span>
          <span>Client filter</span><span>${esc(ssids.clientFilterMode)} (${ssids.clientFilterLen})</span>
          <span>SSID filter</span><span>${esc(ssids.ssidFilterMode)} (${ssids.ssidFilterLen})</span>
        </div>
      </div>
      <div class="panel">
        <h2>Management</h2>
        <div class="row"><button id="dash-recon">Start recon</button>
        <button id="dash-pineap">PineAP</button>
        <button id="dash-reboot" class="danger">Reboot</button></div>
        <p class="muted" style="margin-top:14px">SSID pool: <span id="dash-pool">–</span></p>
      </div>
    </div>`;
  api("/api/pineap/ssids").then((r) => {
    const n = (r.ssids || "").split("\n").filter(Boolean).length;
    const el = $("#dash-pool"); if (el) el.textContent = n + (n === 1 ? " SSID" : " SSIDs");
  }).catch(() => {});
  $("#dash-recon").onclick = () => { location.hash = "#/recon"; };
  $("#dash-pineap").onclick = () => { location.hash = "#/pineap"; };
  $("#dash-reboot").onclick = async () => {
    if (!confirm("Reboot the Pineapple?")) return;
    try { await api("/api/reboot", { method: "POST", body: {} }); toast("Rebooting"); }
    catch (e) { toast(e.message, true); }
  };
  state.cardsTimer = setInterval(async () => {
    if (state.page !== "dashboard") return;
    try {
      const c = await api("/api/dashboard/cards");
      const m = $$("#view .metric");
      if (m.length >= 4) {
        m[0].textContent = c.clientsConnected || "0";
        m[1].textContent = c.previousClients || "0";
        m[2].textContent = c.ssidsSeen.currentSSIDs || "0";
        m[3].textContent = c.reconScansRan || "0";
      }
    } catch (e) {}
  }, 5000);
}

/* ---------------- recon ---------------- */
async function renderRecon() {
  const [status, scans] = await Promise.all([api("/api/recon/status"), api("/api/recon/scans")]);
  const list = Array.isArray(scans) ? scans : [];
  $("#view").innerHTML = `
    <div class="panel">
      <div class="row between">
        <div class="row">
          <button id="recon-toggle" class="primary">${status.scanRunning ? "Stop scan" : "Start scan"}</button>
          <select id="recon-time">
            <option value="30">30 seconds</option>
            <option value="60">1 minute</option>
            <option value="300">5 minutes</option>
            <option value="0">Continuous</option>
          </select>
          <select id="recon-band">
            <option value="0">2.4 GHz</option>
            <option value="1">5 GHz</option>
            <option value="2" selected>2.4 + 5 GHz</option>
          </select>
          <label class="switch"><input type="checkbox" id="recon-auto"> auto handshakes</label>
        </div>
        <div class="muted" id="recon-progress">${status.scanRunning ? status.scanPercent + "%" : "idle"}</div>
      </div>
      <div class="bar" style="margin-top:12px"><i id="recon-bar" style="width:${status.scanPercent || 0}%"></i></div>
    </div>
    <div class="split" style="margin-top:16px">
      <div class="panel">
        <h2>Access points</h2>
        <div id="ap-body" class="empty">Select a scan.</div>
      </div>
      <div class="panel">
        <h2>Scans</h2>
        <div id="scan-list"></div>
      </div>
    </div>`;
  const listEl = $("#scan-list");
  if (!list.length) listEl.innerHTML = '<div class="empty">No scans yet.</div>';
  else listEl.innerHTML = list.slice().reverse().map((s) => `
      <div class="row between" style="padding:8px 0;border-bottom:1px solid var(--line)">
        <button class="link scan-item" data-id="${s.scan_id}">#${s.scan_id} · ${esc(s.date)}</button>
        <button class="link danger-scan" data-id="${s.scan_id}">delete</button>
      </div>`).join("");
  $$(".scan-item").forEach((b) => b.onclick = () => loadAp(b.dataset.id));
  $$(".danger-scan").forEach((b) => b.onclick = async () => {
    if (!confirm("Delete scan #" + b.dataset.id + "?")) return;
    await api("/api/recon/scans/" + b.dataset.id, { method: "DELETE" });
    renderRecon();
  });
  if (list.length) loadAp(list[list.length - 1].scan_id);

  const toggle = $("#recon-toggle");
  toggle.onclick = async () => {
    toggle.disabled = true;
    try {
      if (status.scanRunning) {
        await api("/api/recon/stop", { method: "POST", body: {} });
        toast("Scan stopped");
      } else {
        const r = await api("/api/recon/start", { method: "POST", body: {
          live: false, autoHandshake: $("#recon-auto").checked,
          scan_time: Number($("#recon-time").value), band: $("#recon-band").value } });
        toast("Scan started (#" + r.scanID + ")");
      }
      renderRecon();
    } catch (e) { toast(e.message, true); toggle.disabled = false; }
  };
  state.reconTimer = setInterval(async () => {
    if (state.page !== "recon") return;
    try {
      const s = await api("/api/recon/status");
      const bar = $("#recon-bar"), prog = $("#recon-progress");
      if (bar) bar.style.width = (s.scanPercent || 0) + "%";
      if (prog) prog.textContent = s.scanRunning ? s.scanPercent + "%" : "idle";
      if (status.scanRunning && !s.scanRunning) renderRecon();
    } catch (e) {}
  }, 3000);
}

async function loadAp(id) {
  const body = $("#ap-body");
  if (!body) return;
  body.textContent = "Loading…";
  try {
    const r = await api("/api/recon/scans/" + id + "/ap", { method: "POST", body: {
      search: "", page: 0, pageSize: 100, sortCol: "signal", sortDir: "desc" } });
    if (!r.aps.length) { body.className = "empty"; body.textContent = "No access points recorded."; return; }
    body.className = "";
    body.innerHTML = `<table><thead><tr><th>SSID</th><th>BSSID</th><th>CH</th><th>Signal</th><th>Security</th></tr></thead><tbody>
      ${r.aps.map((a) => `<tr><td>${esc(a.ssid || "<hidden>")}</td><td>${esc(a.bssid)}</td>
        <td>${esc(a.channel)}</td><td>${esc(a.signal)} dBm</td><td>${esc(securityName(a.encryption))}</td></tr>`).join("")}
      </tbody></table>`;
  } catch (e) { body.textContent = e.message; }
}

function securityName(mask) {
  mask = Number(mask) || 0;
  if (mask === 0) return "Open";
  if (mask === 2) return "WEP";
  let s = "";
  if (mask & 16) s += "WPA3 ";
  if (mask & 8) s += "WPA2 ";
  if (mask & 4) s += "WPA ";
  if (!s) s = "WEP ";
  const ent = (mask & Math.pow(2, 33)) !== 0;
  return s + (ent ? "(Enterprise)" : "(PSK)");
}

/* ---------------- pineap ---------------- */
async function renderPineap() {
  const [r, pool, summary] = await Promise.all([
    api("/api/pineap/settings"), api("/api/pineap/ssids"), api("/api/pineap/summary")]);
  const s = r.settings;
  $("#view").innerHTML = `
    <div class="split">
      <div class="panel">
        <h2>PineAP settings</h2>
        <div class="stack">
          <div class="row"><label class="switch"><input type="checkbox" id="p-enable" ${s.enablePineAP ? "checked" : ""}> PineAP enabled</label></div>
          <div class="row"><label class="switch"><input type="checkbox" id="p-karma" ${s.karma ? "checked" : ""}> Karma</label></div>
          <div class="row"><label class="switch"><input type="checkbox" id="p-beacon" ${s.beacon_responses ? "checked" : ""}> Beacon responses</label></div>
          <div class="row"><label class="switch"><input type="checkbox" id="p-capture" ${s.capture_ssids ? "checked" : ""}> Capture SSIDs</label></div>
          <div class="row"><label class="switch"><input type="checkbox" id="p-bcast" ${s.broadcast_ssid_pool ? "checked" : ""}> Broadcast SSID pool</label></div>
          <div class="row"><label class="switch"><input type="checkbox" id="p-random" ${s.broadcast_ssid_pool_random ? "checked" : ""}> Randomize broadcast</label></div>
          <div class="row"><label>Channel <input id="p-channel" style="width:80px" value="${esc(s.ap_channel)}"></label>
          <label>Interface <input id="p-iface" style="width:160px" value="${esc(s.pineap_interface)}"></label></div>
          <div class="row"><button id="p-save" class="primary">Save</button>
          <span class="pill ${summary.karmaNetwork === "on" ? "on" : ""}">karma ${esc(summary.karmaNetwork)}</span></div>
        </div>
      </div>
      <div class="panel">
        <h2>SSID pool</h2>
        <textarea id="p-pool" placeholder="One SSID per line">${esc(pool.ssids)}</textarea>
        <div class="row end" style="margin-top:8px"><button id="p-pool-save">Save pool</button></div>
      </div>
    </div>`;
  $("#p-save").onclick = async () => {
    try {
      await api("/api/pineap/settings", { method: "PUT", body: { mode: r.mode, settings: {
        enablePineAP: $("#p-enable").checked,
        karma: $("#p-karma").checked,
        beacon_responses: $("#p-beacon").checked,
        capture_ssids: $("#p-capture").checked,
        broadcast_ssid_pool: $("#p-bcast").checked,
        broadcast_ssid_pool_random: $("#p-random").checked,
        ap_channel: $("#p-channel").value,
        pineap_interface: $("#p-iface").value,
      }}});
      toast("PineAP settings saved");
    } catch (e) { toast(e.message, true); }
  };
  $("#p-pool-save").onclick = async () => {
    try {
      const want = $("#p-pool").value.split("\n").map((x) => x.trim()).filter(Boolean);
      await api("/api/pineap/ssids", { method: "DELETE", body: {} });
      for (const ssid of want) {
        const b64 = btoa(unescape(encodeURIComponent(ssid)));
        await api("/api/pineap/ssids/ssid", { method: "PUT", body: { ssid: b64 } });
      }
      toast("SSID pool saved (" + want.length + ")");
    } catch (e) { toast(e.message, true); }
  };
}

/* ---------------- clients ---------------- */
async function renderClients() {
  const [cur, prev] = await Promise.all([api("/api/pineap/clients"), api("/api/pineap/previousclients")]);
  const now = Array.isArray(cur) ? cur : [];
  const past = Array.isArray(prev) ? prev : [];
  $("#view").innerHTML = `
    <div class="panel">
      <div class="row between"><h2>Associated / probing clients</h2><button id="c-refresh" class="link">refresh</button></div>
      ${now.length ? `<table><thead><tr><th>MAC</th><th>SSID</th><th>BSSID</th><th>Signal</th><th></th></tr></thead><tbody>
        ${now.map((c) => `<tr><td>${esc(c.client_mac)}</td><td>${esc(c.client_ssid || "")}</td>
          <td>${esc(c.client_bssid || "")}</td><td>${esc(c.signal)}</td>
          <td><button class="link kick" data-mac="${esc(c.client_mac)}">kick</button></td></tr>`).join("")}
        </tbody></table>` : '<div class="empty">No clients seen yet.</div>'}
    </div>
    <div class="panel" style="margin-top:16px">
      <h2>Previous clients</h2>
      ${past.length ? `<table><thead><tr><th>MAC</th><th>SSID</th></tr></thead><tbody>
        ${past.map((c) => `<tr><td>${esc(c.mac)}</td><td>${esc(c.ssid || "")}</td></tr>`).join("")}
        </tbody></table>` : '<div class="empty">No previous clients.</div>'}
    </div>`;
  $("#c-refresh").onclick = renderClients;
  $$(".kick").forEach((b) => b.onclick = async () => {
    try { await api("/api/pineap/clients/kick", { method: "DELETE", body: { mac: b.dataset.mac } });
      toast("Kicked " + b.dataset.mac); } catch (e) { toast(e.message, true); }
  });
}

/* ---------------- filters ---------------- */
async function renderFilters() {
  const [cm, cl, sm, sl] = await Promise.all([
    api("/api/pineap/filters/client/mode"), api("/api/pineap/filters/client/list"),
    api("/api/pineap/filters/ssid/mode"), api("/api/pineap/filters/ssid/list")]);
  $("#view").innerHTML = `
    <div class="split">
      <div class="panel">
        <h2>Client filter</h2>
        <div class="row" style="margin-bottom:10px">
          <select id="cf-mode"><option value="deny" ${cm.mode === "deny" ? "selected" : ""}>Deny list</option>
          <option value="allow" ${cm.mode === "allow" ? "selected" : ""}>Allow list</option></select>
          <button id="cf-save">Save mode</button>
        </div>
        <textarea id="cf-list" placeholder="aa:bb:cc:dd:ee:ff">${esc(cl)}</textarea>
        <div class="row end" style="margin-top:8px"><button id="cf-save-list">Save list</button></div>
      </div>
      <div class="panel">
        <h2>SSID filter</h2>
        <div class="row" style="margin-bottom:10px">
          <select id="sf-mode"><option value="deny" ${sm.mode === "deny" ? "selected" : ""}>Deny list</option>
          <option value="allow" ${sm.mode === "allow" ? "selected" : ""}>Allow list</option></select>
          <button id="sf-save">Save mode</button>
        </div>
        <textarea id="sf-list" placeholder="One SSID per line">${esc(sl)}</textarea>
        <div class="row end" style="margin-top:8px"><button id="sf-save-list">Save list</button></div>
      </div>
    </div>`;
  $("#cf-save").onclick = () => api("/api/pineap/filters/client/mode", { method: "PUT", body: { mode: $("#cf-mode").value } }).then(() => toast("Client filter mode saved"));
  $("#sf-save").onclick = () => api("/api/pineap/filters/ssid/mode", { method: "PUT", body: { mode: $("#sf-mode").value } }).then(() => toast("SSID filter mode saved"));
  $("#cf-save-list").onclick = async () => {
    await api("/api/pineap/filters/client/list", { method: "DELETE", body: { mac: "" } });
    for (const m of $("#cf-list").value.split("\n").map((x) => x.trim()).filter(Boolean))
      await api("/api/pineap/filters/client/list", { method: "PUT", body: { mac: m } });
    toast("Client filter saved");
  };
  $("#sf-save-list").onclick = async () => {
    await api("/api/pineap/filters/ssid/list", { method: "DELETE", body: { ssid: "" } });
    for (const s of $("#sf-list").value.split("\n").map((x) => x.trim()).filter(Boolean))
      await api("/api/pineap/filters/ssid/list", { method: "PUT", body: { ssid: s } });
    toast("SSID filter saved");
  };
}

/* ---------------- modules ---------------- */
async function renderModules() {
  const mods = await api("/api/modules");
  const list = Array.isArray(mods) ? mods : [];
  $("#view").innerHTML = `
    <div class="panel">
      <h2>Installed modules</h2>
      ${list.length ? list.map((m) => `<div class="row between" style="padding:10px 0;border-bottom:1px solid var(--line)">
        <div><strong>${esc(m.name)}</strong><div class="muted">${esc(m.description || "")}</div></div>
        <span class="pill">${esc(m.version || "")}</span></div>`).join("") : '<div class="empty">No modules installed.</div>'}
    </div>
    <div class="panel" style="margin-top:16px">
      <h2>Sideload</h2>
      <p class="muted">Upload a module tar.gz built with the Hak5 module SDK.</p>
      <input type="file" id="mod-file" accept=".tar,.gz,.tgz">
      <div class="row end" style="margin-top:8px"><button id="mod-upload">Install</button></div>
    </div>`;
  $("#mod-upload").onclick = async () => {
    const f = $("#mod-file").files[0];
    if (!f) return toast("Choose a file", true);
    const fd = new FormData();
    fd.append("module", f, f.name);
    try { await api("/api/modules/sideload/tar", { method: "PUT", body: fd }); toast("Module installed"); renderModules(); }
    catch (e) { toast(e.message, true); }
  };
}

/* ---------------- settings ---------------- */
async function renderSettings() {
  const [open, mgmt, wpa, leds, host, tz, res, fw] = await Promise.all([
    api("/api/settings/networking/ap/open"), api("/api/settings/networking/ap/management"),
    api("/api/settings/networking/ap/wpa"), api("/api/settings/leds"),
    api("/api/settings/management/hostname"), api("/api/settings/timezone"),
    api("/api/settings/resources"), api("/api/settings/management/firewall")]);
  const trig = ["default-on", "off", "heartbeat", "timer", "netdev"];
  $("#view").innerHTML = `
    <div class="split">
      <div class="panel">
        <h2>Access points</h2>
        <div class="stack">
          <label>Open SSID<input id="s-open" value="${esc(open.ssid)}"></label>
          <label>Management SSID<input id="s-mgmt" value="${esc(mgmt.ssid)}"></label>
          <label>Management password<input id="s-mgmt-pw" value="${esc(mgmt.password)}"></label>
          <label>WPA SSID<input id="s-wpa" value="${esc(wpa.ssid)}"></label>
          <label>WPA password<input id="s-wpa-pw" value="${esc(wpa.password)}"></label>
          <div class="row end"><button id="s-aps" class="primary">Save access points</button></div>
        </div>
      </div>
      <div class="panel">
        <h2>System</h2>
        <div class="stack">
          <label>Hostname<input id="s-host" value="${esc(host.hostname)}"></label>
          <label>Timezone<input id="s-tz" value="${esc(tz.timezone)}"></label>
          <div class="row"><button id="s-host-save">Save</button>
          <label class="switch"><input type="checkbox" id="s-allow-wan" ${fw.allowWan ? "checked" : ""}> allow WAN management</label></div>
          <hr style="border-color:var(--line)">
          <h2 style="margin:0">LEDs</h2>
          ${leds.LEDs.map((l) => `<label>${esc(l.name)} <select class="led" data-id="${esc(l.id)}">
            ${trig.map((t) => `<option ${t === l.trigger ? "selected" : ""}>${t}</option>`).join("")}</select></label>`).join("")}
          <div class="row end"><button id="s-led">Save LEDs</button></div>
        </div>
      </div>
    </div>
    <div class="split" style="margin-top:16px">
      <div class="panel">
        <h2>Storage</h2>
        <table><thead><tr><th>Mount</th><th>FS</th><th>Used</th><th>Free</th></tr></thead><tbody>
          ${(Array.isArray(res) ? res : []).map((r) => `<tr><td>${esc(r.mount)}</td><td>${esc(r.format)}</td>
            <td>${esc(r.usep)}</td><td>${Math.round(Number(r.available) / 1048576)} MB</td></tr>`).join("")}
        </tbody></table>
      </div>
      <div class="panel">
        <h2>Root password</h2>
        <div class="stack">
          <label>Current<input id="pw-old" type="password"></label>
          <label>New<input id="pw-new" type="password"></label>
          <label>Confirm<input id="pw-conf" type="password"></label>
          <div class="row end"><button id="pw-save">Change password</button></div>
        </div>
      </div>
    </div>`;
  $("#s-aps").onclick = async () => {
    try {
      await api("/api/settings/networking/ap/open", { method: "PUT", body: { ssid: $("#s-open").value } });
      await api("/api/settings/networking/ap/management", { method: "PUT", body: {
        ssid: $("#s-mgmt").value, password: $("#s-mgmt-pw").value, enabled: true } });
      await api("/api/settings/networking/ap/wpa", { method: "PUT", body: {
        ssid: $("#s-wpa").value, password: $("#s-wpa-pw").value, auth: "psk2+ccmp" } });
      toast("Access points saved");
    } catch (e) { toast(e.message, true); }
  };
  $("#s-host-save").onclick = async () => {
    try {
      await api("/api/settings/management/hostname", { method: "PUT", body: { hostname: $("#s-host").value } });
      await api("/api/settings/timezone", { method: "PUT", body: { timezone: $("#s-tz").value } });
      await api("/api/settings/management/firewall", { method: "PUT", body: {
        allowAll: false, allowOpen: false, allowEvil: false, allowWan: $("#s-allow-wan").checked } });
      toast("Saved");
    } catch (e) { toast(e.message, true); }
  };
  $("#s-led").onclick = async () => {
    for (const sel of $$(".led"))
      await api("/api/settings/leds", { method: "PUT", body: { id: sel.dataset.id, trigger: sel.value } });
    toast("LEDs saved");
  };
  $("#pw-save").onclick = async () => {
    try {
      await api("/api/settings/users/password", { method: "PUT", body: {
        old_password: $("#pw-old").value, new_password: $("#pw-new").value,
        confirm_password: $("#pw-conf").value } });
      toast("Password changed");
      $("#pw-old").value = $("#pw-new").value = $("#pw-conf").value = "";
    } catch (e) { toast(e.message, true); }
  };
}

boot();
