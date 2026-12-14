/* api_system.c - status, setup, dashboard, logging, diagnostics
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "app.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <time.h>

static const char *changelog_text(void)
{
    static char *cached;
    if (cached) return cached;
    size_t len = 0;
    char *data = read_file(rooted("/etc/pineapple/changelog"), &len);
    cached = data ? data : xstrdup("");
    return cached;
}

int h_status(http_req *req, http_res *res)
{
    jval *o = json_obj();
    json_obj_setstr(o, "versionString", MK7_VERSION_LONG);
    json_obj_setstr(o, "version", MK7_VERSION);
    json_obj_setint(o, "uptime", sys_uptime());
    char *hn = sys_hostname();
    json_obj_setstr(o, "hostname", hn);
    free(hn);
    json_obj_setint(o, "time", (long long)now_sec());
    jval *warn = json_obj();
    json_obj_setbool(warn, "time", 0);
    json_obj_setbool(warn, "filters", 0);
    jval *usb = json_obj();
    json_obj_setbool(usb, "show", 0);
    json_obj_setstr(usb, "type", "");
    json_obj_setbool(usb, "driver", 0);
    json_obj_setstr(usb, "driver_name", "");
    json_obj_set(warn, "usb_radio", usb);
    json_obj_set(o, "warnings", warn);
    json_obj_setbool(o, "adapter_presence", 0);
    json_obj_setstr(o, "critical", "");
    http_send_json(req, res, 200, o);
    return 0;
}

int h_device(http_req *req, http_res *res)
{
    jval *o = json_obj();
    json_obj_setstr(o, "device", MK7_DEVICE);
    http_send_json(req, res, 200, o);
    return 0;
}

int h_login(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    const char *user = json_gets(body, "username", "");
    const char *pass = json_gets(body, "password", "");
    char *tok = auth_login(user, pass);
    json_free(body);
    if (!tok) {
        LOGW("login failed from %s", req->peer);
        http_send_json(req, res, 401, json_err_obj("Invalid Credentials"));
        return 0;
    }
    jval *o = json_obj();
    json_obj_setstr(o, "token", tok);
    free(tok);
    http_send_json(req, res, 200, o);
    return 0;
}

int h_logout(http_req *req, http_res *res)
{
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_setup_required(http_req *req, http_res *res)
{
    int reqd = file_exists(rooted("/etc/pineapple/setup_required"));
    jval *o = json_obj();
    json_obj_setbool(o, "required", reqd);
    json_obj_setbool(o, "usb_enroll", 0);
    json_obj_setbool(o, "flash_error", 0);
    http_send_json(req, res, 200, o);
    return 0;
}

int h_setup_verified(http_req *req, http_res *res)
{
    int reqd = file_exists(rooted("/etc/pineapple/setup_required"));
    jval *o = json_obj();
    json_obj_setint(o, "verified", reqd ? 0 : 1);
    json_obj_setstr(o, "changelog", changelog_text());
    http_send_json(req, res, 200, o);
    return 0;
}

int h_setup_local(http_req *req, http_res *res)
{
    if (!file_exists(rooted("/etc/pineapple/setup_required"))) {
        http_send_json(req, res, 500,
            json_err_obj("stat /etc/pineapple/setup_required: no such file or directory"));
        return 0;
    }
    jval *o = json_obj();
    json_obj_setint(o, "verified", 0);
    json_obj_setstr(o, "changelog", changelog_text());
    http_send_json(req, res, 200, o);
    return 0;
}

static int ensure_wireless_defaults(void)
{
    /* Create a stock-compatible wireless config when none exists, so the
       control plane is usable on a freshly flashed OpenWrt base. */
    uci_package *w = uci_load("wireless");
    if (uci_count(w, "wifi-device") > 0) { uci_free(w); return 0; }
    uci_section *r = uci_add(w, "wifi-device", "radio0");
    uci_sec_set(r, "type", "mac80211");
    uci_sec_set(r, "channel", "11");
    uci_sec_set(r, "hwmode", "11g");
    uci_sec_set(r, "path", "platform/10300000.wmac");
    uci_sec_set(r, "htmode", "HT20");
    uci_sec_set(r, "country", "US");
    const char *ifaces[4] = {"wlan0", "wlan0-1", "wlan0-2", "wlan0-3"};
    const char *ssids[4] = {"Pineapple_Open", "Pineapple_0000", "PineAP_Enterprise", "PineAP_WPA"};
    const char *encs[4] = {"none", "psk2+ccmp", "wpa2+ccmp", "psk2+ccmp"};
    for (int i = 0; i < 4; i++) {
        uci_section *s = uci_add(w, "wifi-iface", NULL);
        uci_sec_set(s, "device", "radio0");
        uci_sec_set(s, "ifname", ifaces[i]);
        uci_sec_set(s, "network", "lan");
        uci_sec_set(s, "mode", "ap");
        uci_sec_set(s, "ssid", ssids[i]);
        uci_sec_set(s, "encryption", encs[i]);
        if (i) uci_sec_set(s, "key", "pineapplesareyummy");
        if (i == 1) uci_sec_set(s, "macaddr", "02:00:00:00:00:00");
        if (i == 2) uci_sec_set(s, "macaddr", "00:11:22:33:44:55");
        if (i == 3) uci_sec_set(s, "macaddr", "00:13:37:BE:EF:00");
        int disabled = i >= 2;
        uci_sec_setb(s, "disabled", disabled);
        uci_sec_setb(s, "hidden", 0);
    }
    uci_section *mon = uci_add(w, "wifi-iface", NULL);
    uci_sec_set(mon, "device", "radio0");
    uci_sec_set(mon, "ifname", "wlan1");
    uci_sec_set(mon, "mode", "monitor");
    uci_sec_set(mon, "default_disabled", "1");
    uci_section *sta = uci_add(w, "wifi-iface", NULL);
    uci_sec_set(sta, "device", "radio0");
    uci_sec_set(sta, "ifname", "wlan2");
    uci_sec_set(sta, "network", "wcli");
    uci_sec_set(sta, "mode", "sta");
    uci_sec_set(sta, "ssid", "Pineapple_0200");
    uci_sec_set(sta, "default_disabled", "1");
    w->dirty = 1;
    uci_save(w);
    uci_free(w);
    return 0;
}

static void set_filter_mode(const char *kind, const char *mode)
{
    uci_put("pineap", "@config[0]", str_eq(kind, "mac") ? "mac_filter" : "ssid_filter",
            mode ? mode : "deny");
}

int h_setup(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    const char *pw = json_gets(body, "password", "");
    const char *cpw = json_gets(body, "confirm_password", "");
    if (!pw || strlen(pw) < 8 || strlen(pw) > 63) {
        http_send_json(req, res, 400, json_err_obj("Password must be between 8 and 63 characters"));
        json_free(body); return 0;
    }
    if (cpw && *cpw && strcmp(pw, cpw)) {
        http_send_json(req, res, 400, json_err_obj("Passwords must match."));
        json_free(body); return 0;
    }
    char err[256] = "";
    if (auth_set_password("root", pw, err, sizeof(err))) {
        http_send_json(req, res, 400, json_err_obj(err));
        json_free(body); return 0;
    }
    const char *tz = json_gets(body, "timezone", "UTC");
    uci_put("system", "system", "timezone", tz);
    const char *host = json_gets(body, "hostname", NULL);
    if (host && *host) uci_put("system", "system", "hostname", host);
    const char *country = json_gets(body, "current_country", "US");
    const char *mgmt = json_gets(body, "management_ssid", "Pineapple_0000");
    const char *open = json_gets(body, "open_ssid", "Pineapple_Open");
    const char *mpw = json_gets(body, "management_password", "pineapplesareyummy");

    ensure_wireless_defaults();
    uci_package *w = uci_load("wireless");
    for (uci_section *s = w->sections; s; s = s->next) {
        if (!str_eq(s->type, "wifi-iface")) continue;
        const char *in = uci_sec_get(s, "ifname");
        if (!in) continue;
        if (str_eq(in, "wlan0")) {
            uci_sec_set(s, "ssid", open);
            uci_sec_set(s, "disabled", json_getb(body, "disableOpenAP", 0) ? "1" : "0");
            uci_sec_set(s, "hidden", json_getb(body, "hideOpenAP", 0) ? "1" : "0");
        } else if (str_eq(in, "wlan0-1")) {
            uci_sec_set(s, "ssid", mgmt);
            uci_sec_set(s, "key", (mpw && *mpw) ? mpw : "pineapplesareyummy");
            uci_sec_set(s, "disabled", json_getb(body, "disableManagementAP", 0) ? "1" : "0");
            uci_sec_set(s, "hidden", json_getb(body, "hideManagementAP", 0) ? "1" : "0");
        }
    }
    uci_section *r0 = uci_find(w, "radio0");
    if (r0) uci_sec_set(r0, "country", country);
    w->dirty = 1;
    uci_save(w);
    uci_free(w);

    set_filter_mode("mac", json_gets(body, "client_filter_mode", "deny"));
    set_filter_mode("ssid", json_gets(body, "ssid_filter_mode", "deny"));
    const char *cf = json_gets(body, "client_filter", "");
    if (cf && *cf) {
        char **v = NULL;
        int n = str_split(cf, '\n', &v, 0);
        for (int i = 0; i < n; i++) {
            char *x = str_trim(v[i]);
            if (*x) store_filter_add("mac", x);
        }
        str_freev(v, n);
    }
    const char *sf = json_gets(body, "ssid_filter", "");
    if (sf && *sf) {
        char **v = NULL;
        int n = str_split(sf, '\n', &v, 0);
        for (int i = 0; i < n; i++) {
            char *x = str_trim(v[i]);
            if (*x) store_filter_add("ssid", x);
        }
        str_freev(v, n);
    }
    unlink(rooted("/etc/pineapple/setup_required"));
    unlink(rooted("/etc/pineapple/booting"));
    notify("Setup", 4, "Setup complete");
    json_free(body);
    LOGI("setup completed");
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_reboot(http_req *req, http_res *res)
{
    notify("System", 4, "Rebooting");
    http_send_json(req, res, 200, json_ok());
    if (!is_mock()) {
        if (fork() == 0) { sleep(1); sys_reboot(); _exit(0); }
    }
    return 0;
}

int h_shutdown(http_req *req, http_res *res)
{
    http_send_json(req, res, 200, json_ok());
    if (!is_mock()) {
        if (fork() == 0) { sleep(1); sys_shutdown(); _exit(0); }
    }
    return 0;
}

int h_check_updating(http_req *req, http_res *res)
{
    jval *o = json_obj();
    json_obj_setbool(o, "updating", 0);
    json_obj_setstr(o, "version", "");
    http_send_json(req, res, 200, o);
    return 0;
}

static int count_recon_aps(void)
{
    recon_scan scans[64];
    return store_scan_list(scans, 64);
}

int h_dashboard_cards(http_req *req, http_res *res)
{
    char *cpu = sys_cpu_usage();
    char *mem = sys_mem_usage();
    jval *sys = json_obj();
    json_obj_setstr(sys, "cpuUsage", cpu);
    json_obj_setstr(sys, "memoryUsage", mem);
    json_obj_setstr(sys, "temperature", "--");
    jval *disk = json_obj();
    json_obj_setstr(disk, "rootUsage", "0%");
    int clients = 0;
    char *cs = pineap_request("clients", NULL);
    if (cs) {
        jval *v = json_parse_str(cs);
        if (v && v->t == JARR) clients = (int)json_len(v);
        json_free(v);
        free(cs);
    }
    char **pm = NULL, **ps = NULL;
    int np = 0;
    store_prevclient_list(&pm, &ps, &np);
    for (int i = 0; i < np; i++) { free(pm[i]); free(ps[i]); }
    free(pm); free(ps);
    jval *o = json_obj();
    json_obj_set(o, "systemStatus", sys);
    json_obj_set(o, "diskUsage", disk);
    char buf[32];
    snprintf(buf, sizeof buf, "%d", clients);
    json_obj_setstr(o, "clientsConnected", clients ? buf : "");
    snprintf(buf, sizeof buf, "%d", np);
    json_obj_setstr(o, "previousClients", buf);
    jval *seen = json_obj();
    json_obj_setstr(seen, "totalSSIDs", "0");
    json_obj_setstr(seen, "currentSSIDs", "0");
    json_obj_set(o, "ssidsSeen", seen);
    jval *traffic = json_obj();
    json_obj_setstr(traffic, "first", "");
    json_obj_setstr(traffic, "second", "");
    json_obj_setstr(traffic, "third", "");
    json_obj_set(o, "mostPopularTraffic", traffic);
    json_obj_setint(o, "totalBandwidthUsed", 0);
    json_obj_setint(o, "reconScansRan", count_recon_aps());
    free(cpu); free(mem);
    http_send_json(req, res, 200, o);
    return 0;
}

int h_dashboard_news(http_req *req, http_res *res)
{
    /* The stock server fetches the Hak5 news feed. We fail closed the same
       way when there is no internet route. */
    char *out = NULL;
    int rc = run_shell("wget -q -T 4 -O - https://downloads.hak5.org/api/devices/wifipineapplemk7/news 2>/dev/null",
                       &out, NULL, 6000);
    if (rc != 0 || !out || !*out) {
        free(out);
        http_send_json(req, res, 500,
            json_err_obj("Get \"https://downloads.hak5.org/api/devices/wifipineapplemk7/news\": context deadline exceeded (Client.Timeout exceeded while awaiting headers)"));
        return 0;
    }
    jval *v = json_parse_str(out);
    free(out);
    if (!v) v = json_arr();
    http_send_json(req, res, 200, v);
    return 0;
}

int h_dashboard_ws(http_req *req, http_res *res)
{
    if (http_ws_upgrade(req, res)) {
        http_send_error(req, res, 400, "WebSocket upgrade failed");
        return 0;
    }
    /* Push a small status frame every two seconds until the peer leaves. */
    for (int i = 0; i < 900; i++) {
        jval *o = json_obj();
        json_obj_setstr(o, "type", "status");
        char *cpu = sys_cpu_usage();
        json_obj_setstr(o, "cpu", cpu);
        free(cpu);
        char *s = json_dump(o);
        json_free(o);
        if (http_ws_send(req->fd, 1, s, strlen(s))) { free(s); break; }
        free(s);
        struct timespec ts = {2, 0};
        nanosleep(&ts, NULL);
    }
    return 2;
}

int h_checkonline(http_req *req, http_res *res)
{
    jval *o = json_obj();
    int online = 0;
    if (!is_mock()) {
        char *out = NULL;
        int rc = run_shell("wget -q -T 3 -O /dev/null http://connectivitycheck.gstatic.com/generate_204 2>/dev/null", &out, NULL, 5000);
        online = rc == 0;
        free(out);
    }
    json_obj_setbool(o, "online", online);
    http_send_json(req, res, 200, o);
    return 0;
}

int h_lookup_oui(http_req *req, http_res *res)
{
    const char *mac = req->nparams ? req->params[0] : "";
    char pfx[7] = {0};
    int k = 0;
    for (const char *p = mac; *p && k < 6; p++)
        if (isxdigit((unsigned char)*p)) pfx[k++] = (char)toupper((unsigned char)*p);
    pfx[k] = 0;
    char *vendor = NULL;
    char *data = read_file(rooted("/etc/pineapple/ouis"), NULL);
    if (data && k >= 6) {
        char *p = data;
        while (p && *p) {
            char *nl = strchr(p, '\n');
            if (nl) *nl = 0;
            if (!strncasecmp(p, pfx, 6)) {
                char *tab = strchr(p, '\t');
                if (!tab) tab = strchr(p, ' ');
                if (tab) {
                    while (*tab == '\t' || *tab == ' ') tab++;
                    vendor = xstrdup(tab);
                }
                break;
            }
            p = nl ? nl + 1 : NULL;
        }
    }
    free(data);
    jval *o = json_obj();
    json_obj_setbool(o, "available", vendor != NULL);
    json_obj_setstr(o, "vendor", vendor ? vendor : "");
    free(vendor);
    http_send_json(req, res, 200, o);
    return 0;
}

/* ---- log streaming ---- */
static int stream_file_tail(http_req *req, const char *path, int follow)
{
    char head[256];
    snprintf(head, sizeof(head),
             "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
             "Cache-Control: no-cache\r\nConnection: keep-alive\r\n"
             "X-Accel-Buffering: no\r\n\r\n");
    if (write(req->fd, head, strlen(head)) <= 0) return 2;
    FILE *f = fopen(rooted(path), "r");
    if (!f) { close(req->fd); return 2; }
    /* Start with a small tail so the console is not empty on open, then
       follow new lines. */
    fseek(f, 0, SEEK_END);
    long end = ftell(f);
    long start = end > 8192 ? end - 8192 : 0;
    fseek(f, start, SEEK_SET);
    char line[4096];
    int idle = 0;
    if (start > 0 && fgets(line, sizeof(line), f)) { /* discard partial line */ }
    for (;;) {
        if (fgets(line, sizeof(line), f)) {
            char payload[8192];
            int n = snprintf(payload, sizeof(payload), "data: %s\n\n", line);
            if (write(req->fd, payload, (size_t)n) <= 0) break;
            idle = 0;
        } else {
            struct timespec ts = {1, 0};
            nanosleep(&ts, NULL);
            if (!follow) break;
            if (++idle > 30) {
                if (write(req->fd, ": ping\n\n", 8) <= 0) break;
                idle = 0;
            }
        }
    }
    fclose(f);
    return 2;
}

int h_logging_system(http_req *req, http_res *res)
{
    (void)res;
    return stream_file_tail(req, "/var/log/messages", 1);
}

int h_logging_pineap(http_req *req, http_res *res)
{
    (void)res;
    return stream_file_tail(req, "/var/log/pineap.log", 1);
}

int h_klog(http_req *req, http_res *res)
{
    (void)res;
    return stream_file_tail(req, "/var/log/kern.log", 1);
}

int h_slog(http_req *req, http_res *res)
{
    (void)res;
    return stream_file_tail(req, "/var/log/messages", 1);
}

static int add_log_lines(jval *arr, const char *data, int max_lines)
{
    const char *p = data ? data : "";
    int total = 0, idx = 0, added = 0;
    for (const char *q = p; *q; ) {
        const char *e = strchr(q, '\n');
        if (e) { total++; q = e + 1; }
        else { if (*q) total++; break; }
    }
    int skip = total > max_lines ? total - max_lines : 0;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n > 1024) n = 1024;
        if (n > 0 && idx++ >= skip) {
            char *line = xstrndup(p, n);
            json_arr_add(arr, json_str(line));
            free(line);
            added++;
        }
        if (!e) break;
        p = e + 1;
    }
    return added;
}

int h_logs_tail(http_req *req, http_res *res)
{
    const char *source = http_query_get(req, "source");
    jval *arr = json_arr();
    jval *o = json_obj();
    if (!is_mock()) {
        /* OpenWrt's logd keeps the system log in memory, so read it with
           logread/dmesg rather than expecting /var/log/messages. */
        const char *cmd = "logread";
        if (source && str_eq(source, "kernel")) cmd = "dmesg";
        else if (source && str_eq(source, "pineap"))
            cmd = "logread | grep -iE 'pineap|mk7d'";
        char *out = run_out("%s", cmd);
        add_log_lines(arr, out, 60);
        free(out);
        json_obj_setbool(o, "reset", 1);
        json_obj_setint(o, "offset", 0);
        json_obj_set(o, "lines", arr);
        http_send_json(req, res, 200, o);
        return 0;
    }
    const char *path = "/var/log/messages";
    if (source && str_eq(source, "pineap")) path = "/var/log/pineap.log";
    else if (source && str_eq(source, "kernel")) path = "/var/log/kern.log";
    size_t len = 0;
    char *data = read_file(rooted(path), &len);
    long offset = -1;
    const char *os = http_query_get(req, "offset");
    if (os && *os) offset = atol(os);
    long start;
    if (offset >= 0 && (size_t)offset <= len)
        start = offset;
    else
        start = len > 8192 ? (long)len - 8192 : 0;
    if (data) add_log_lines(arr, data + start, 120);
    json_obj_setbool(o, "reset", 0);
    json_obj_setint(o, "offset", (long long)len);
    json_obj_set(o, "lines", arr);
    free(data);
    http_send_json(req, res, 200, o);
    return 0;
}

int h_logging_location(http_req *req, http_res *res)
{
    jval *o = json_obj();
    if (!strcmp(req->method, "GET")) {
        char *loc = uci_str("pineap", "@config[0]", "recon_db_path");
        char *dir = xstrdup(loc ? loc : "/root/");
        char *slash = strrchr(dir, '/');
        if (slash && slash != dir) *slash = 0;
        json_obj_setstr(o, "location", dir);
        free(dir);
        free(loc);
        http_send_json(req, res, 200, o);
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    const char *loc = body ? json_gets(body, "location", NULL) : NULL;
    if (!loc || loc[0] != '/') {
        json_free(body);
        http_send_json(req, res, 400, json_err_obj("Invalid location"));
        return 0;
    }
    uci_put("pineap", "@config[0]", "hostapd_db_path", loc);
    free(uci_str("pineap", "@config[0]", "hostapd_db_path"));
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_dinfo(http_req *req, http_res *res)
{
    buf_t b; buf_init(&b);
    char *cpu = read_file(rooted("/proc/cpuinfo"), NULL);
    if (cpu) buf_adds(&b, cpu);
    free(cpu);
    char *mem = read_file(rooted("/proc/meminfo"), NULL);
    if (mem) buf_adds(&b, mem);
    free(mem);
    char *osrel = read_file(rooted("/etc/openwrt_release"), NULL);
    if (osrel) buf_adds(&b, osrel);
    free(osrel);
    char *v = buf_steal(&b);
    jval *s = json_str(v);
    free(v);
    http_send_json(req, res, 200, s);
    return 0;
}

int h_diagnostics_start(http_req *req, http_res *res)
{
    char *out = xstrdup(rooted("/tmp/mk7diag.txt"));
    char *done = xstrdup(rooted("/tmp/mk7diag.done"));
    char *script = xstrdup(rooted("/etc/pineapple/diagnostics.sh"));
    unlink(out);
    unlink(done);
    if (fork() == 0) {
        if (file_exists(script))
            run_q("/bin/sh %s > %s 2>&1; touch %s", script, out, done);
        else
            run_q("{ echo '== MK7OSS diagnostics =='; date; uname -a; "
                  "cat /etc/openwrt_release 2>/dev/null; df -h; free; "
                  "ip addr; ip route; iw dev; logread | tail -n 200; "
                  "dmesg | tail -n 200; ps w; } > %s 2>&1; touch %s",
                  out, done);
        _exit(0);
    }
    free(out); free(done); free(script);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_diagnostics_status(http_req *req, http_res *res)
{
    char *out = read_file(rooted("/tmp/mk7diag.txt"), NULL);
    jval *o = json_obj();
    json_obj_setbool(o, "completed", file_exists(rooted("/tmp/mk7diag.done")));
    json_obj_setstr(o, "output", out ? out : "");
    free(out);
    http_send_json(req, res, 200, o);
    return 0;
}

int h_firmware_update(http_req *req, http_res *res)
{
    const char *data = NULL;
    size_t len = 0;
    char *filename = NULL;
    const char *ct = http_header_get(req, "Content-Type");
    if (ct && strstr(ct, "multipart/form-data")) {
        if (http_multipart_get(req, "firmware", &data, &len, &filename) &&
            http_multipart_get(req, "upgrade.bin", &data, &len, &filename)) {
            http_send_json(req, res, 400, json_err_obj("No firmware file"));
            return 0;
        }
    } else {
        data = req->body;
        len = req->body_len;
    }
    if (!len) { http_send_json(req, res, 400, json_err_obj("Empty upload")); free(filename); return 0; }
    char *tmp = xstrdup(rooted("/tmp/webupgrade.bin"));
    if (write_file(tmp, data, len)) {
        free(tmp); free(filename);
        http_send_json(req, res, 500, json_err_obj("Could not store upload"));
        return 0;
    }
    free(tmp);
    LOGI("firmware upload: %s (%zu bytes)", filename ? filename : "raw", len);
    free(filename);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_firmware_upgrading(http_req *req, http_res *res)
{
    jval *o = json_obj();
    json_obj_setbool(o, "upgrading", 0);
    json_obj_setbool(o, "upgradeError", 0);
    json_obj_setstr(o, "upgradeStatus", "");
    http_send_json(req, res, 200, o);
    return 0;
}

int h_update_apply(http_req *req, http_res *res)
{
    if (!file_exists(rooted("/tmp/webupgrade.bin"))) {
        http_send_json(req, res, 400, json_err_obj("No firmware ready to install"));
        return 0;
    }
    http_send_json(req, res, 200, json_ok());
    if (!is_mock())
        if (fork() == 0) { sleep(1); run_q("sysupgrade -n /tmp/webupgrade.bin"); _exit(0); }
    return 0;
}

int h_update_reinstall(http_req *req, http_res *res)
{
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_update_channel(http_req *req, http_res *res)
{
    jval *o = json_obj();
    if (!strcmp(req->method, "GET")) {
        char *ch = read_file(rooted("/etc/pineapple/update_channel"), NULL);
        char *t = ch ? str_trim(ch) : NULL;
        json_obj_setstr(o, "channel", (t && *t) ? t : "stable");
        free(ch);
        http_send_json(req, res, 200, o);
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    const char *ch = body ? json_gets(body, "channel", "stable") : "stable";
    if (strcmp(ch, "stable") && strcmp(ch, "alpha") && strcmp(ch, "beta")) {
        json_free(body);
        http_send_json(req, res, 400, json_err_obj("Invalid update channel"));
        return 0;
    }
    char *tmp = xstrdup(rooted("/etc/pineapple/update_channel"));
    write_file(tmp, ch, strlen(ch));
    free(tmp);
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

static char *ota_default_url(void)
{
    char *u = read_file(rooted("/etc/pineapple/update_url"), NULL);
    if (u) {
        char *t = str_trim(u);
        if (*t) { char *r = xstrdup(t); free(u); return r; }
        free(u);
    }
    return xstrdup("https://api.github.com/repos/Epickitrolaz/mk7oss/releases?per_page=30");
}

static int ota_wget(const char *url, const char *out, int timeout_s)
{
    if (!url || !*url || strchr(url, '\'') || strchr(url, '\n')) return -1;
    char *cmd = xasprintf("/usr/bin/wget -q -T %d --ca-certificate=/etc/ssl/certs/ca-certificates.crt "
                          "-U mk7oss-ota -O '%s' '%s' 2>/dev/null",
                          timeout_s, out, url);
    char *o = NULL;
    int rc = run_shell(cmd, &o, NULL, timeout_s * 1000 + 5000);
    free(o);
    free(cmd);
    return rc;
}

static void sha256_hex(const unsigned char *d, size_t n, char out[65])
{
    unsigned char h[32];
    sha256(d, n, h);
    static const char hexc[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out[i * 2] = hexc[h[i] >> 4];
        out[i * 2 + 1] = hexc[h[i] & 15];
    }
    out[64] = 0;
}

static char *ota_sha_from_body(const char *body)
{
    if (!body) return NULL;
    const char *p = body;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        char *line = xstrndup(p, len);
        char *low = xstrdup(line);
        for (char *q = low; *q; q++) *q = (char)tolower((unsigned char)*q);
        char *hit = strstr(low, "sha256:");
        if (hit) {
            char *v = line + (hit - low) + 7;
            while (*v == ' ' || *v == '\t' || *v == '*') v++;
            char hex[65]; int n = 0;
            while (n < 64 && isxdigit((unsigned char)v[n])) { hex[n] = (char)tolower((unsigned char)v[n]); n++; }
            hex[n] = 0;
            if (n == 64) {
                free(low); free(line);
                return xstrdup(hex);
            }
        }
        free(low); free(line);
        if (!nl) break;
        p = nl + 1;
    }
    return NULL;
}

static char *ota_current_version(void)
{
    char *v = read_file(rooted("/etc/pineapple/version"), NULL);
    if (!v) return xstrdup("2.1.3");
    char *nl = strchr(v, '\n');
    if (nl) *nl = 0;
    char *t = str_trim(v);
    char *r = xstrdup(*t ? t : "2.1.3");
    free(v);
    return r;
}

int h_update_refresh(http_req *req, http_res *res)
{
    (void)req;
    char *channel = read_file(rooted("/etc/pineapple/update_channel"), NULL);
    char *ct = channel ? str_trim(channel) : NULL;
    if (!ct || !*ct) ct = "stable";
    char *ch = xstrdup(ct);
    free(channel);
    char *cur = ota_current_version();
    jval *out = json_obj();
    json_obj_setbool(out, "available", 0);
    json_obj_setstr(out, "channel", ch);
    json_obj_setstr(out, "currentVersion", cur);
    if (is_mock()) {
        free(ch); free(cur);
        json_free(out);
        http_send_json(req, res, 400, json_err_obj("Device is not online"));
        return 0;
    }
    char *url = ota_default_url();
    char *json_path = xstrdup(rooted("/tmp/mk7_releases.json"));
    unlink(json_path);
    int rc = ota_wget(url, json_path, 20);
    free(url);
    size_t len = 0;
    char *data = rc == 0 ? read_file(json_path, &len) : NULL;
    unlink(json_path);
    free(json_path);
    if (!data || !len) {
        free(data); free(ch); free(cur); json_free(out);
        http_send_json(req, res, 400, json_err_obj("Device is not online"));
        return 0;
    }
    jval *rels = json_parse(data, len);
    free(data);
    if (!rels || rels->t != JARR) {
        json_free(rels); free(ch); free(cur); json_free(out);
        http_send_json(req, res, 500, json_err_obj("Invalid update response"));
        return 0;
    }
    int want_pre = str_eq(ch, "alpha");
    jval *chosen_rel = NULL, *chosen_asset = NULL;
    for (size_t i = 0; i < rels->u.a.n; i++) {
        jval *r = rels->u.a.v[i];
        if (!r || r->t != JOBJ) continue;
        if (json_getb(r, "draft", 0)) continue;
        int pre = json_getb(r, "prerelease", 0);
        if (want_pre != pre) continue;
        const char *tag = json_gets(r, "tag_name", "");
        if (!want_pre && strstr(tag, "alpha")) continue;
        jval *assets = json_get(r, "assets");
        if (!assets || assets->t != JARR) continue;
        for (size_t j = 0; j < assets->u.a.n; j++) {
            jval *a = assets->u.a.v[j];
            if (!a || a->t != JOBJ) continue;
            const char *name = json_gets(a, "name", "");
            if (strstr(name, "sysupgrade") && str_endswith(name, ".bin")) {
                chosen_rel = r; chosen_asset = a; break;
            }
        }
        if (chosen_rel) break;
    }
    char *cache_path = xstrdup(rooted("/tmp/mk7_update.json"));
    if (chosen_rel && chosen_asset) {
        const char *tag = json_gets(chosen_rel, "tag_name", "");
        const char *name = json_gets(chosen_rel, "name", "");
        const char *body = json_gets(chosen_rel, "body", "");
        const char *published = json_gets(chosen_rel, "published_at", "");
        const char *asset_name = json_gets(chosen_asset, "name", "");
        const char *dl = json_gets(chosen_asset, "browser_download_url", "");
        char *sha = ota_sha_from_body(body);
        json_obj_setbool(out, "available", 1);
        json_obj_setstr(out, "tag", tag);
        json_obj_setstr(out, "version", *name ? name : tag);
        json_obj_setstr(out, "notes", body);
        json_obj_setstr(out, "publishedAt", published);
        json_obj_setstr(out, "asset", asset_name);
        json_obj_setstr(out, "downloadUrl", dl);
        json_obj_setint(out, "size", json_geti(chosen_asset, "size", 0));
        json_obj_setstr(out, "sha256", sha ? sha : "");
        char *dump = json_dump(out);
        write_file(cache_path, dump, strlen(dump));
        free(dump);
        free(sha);
    } else {
        unlink(cache_path);
    }
    free(cache_path);
    json_free(rels);
    free(ch); free(cur);
    http_send_json(req, res, 200, out);
    return 0;
}

int h_update_download(http_req *req, http_res *res)
{
    (void)req;
    if (is_mock()) {
        http_send_json(req, res, 400, json_err_obj("Device is not online"));
        return 0;
    }
    char *cache_path = xstrdup(rooted("/tmp/mk7_update.json"));
    size_t len = 0;
    char *raw = read_file(cache_path, &len);
    free(cache_path);
    jval *info = raw ? json_parse(raw, len) : NULL;
    free(raw);
    if (!info || !json_getb(info, "available", 0)) {
        json_free(info);
        http_send_json(req, res, 400, json_err_obj("No update selected"));
        return 0;
    }
    const char *url = json_gets(info, "downloadUrl", "");
    const char *sha = json_gets(info, "sha256", "");
    long long expect = json_geti(info, "size", 0);
    char *out = xstrdup(rooted("/tmp/webupgrade.bin"));
    unlink(out);
    if (ota_wget(url, out, 240)) {
        unlink(out); free(out); json_free(info);
        http_send_json(req, res, 500, json_err_obj("Download failed"));
        return 0;
    }
    struct stat st;
    if (stat(out, &st) || st.st_size <= 0) {
        unlink(out); free(out); json_free(info);
        http_send_json(req, res, 500, json_err_obj("Download failed"));
        return 0;
    }
    if (expect > 0 && (long long)st.st_size != expect) {
        unlink(out); free(out); json_free(info);
        http_send_json(req, res, 500, json_err_obj("Firmware size mismatch"));
        return 0;
    }
    if (sha && strlen(sha) == 64) {
        size_t flen = 0;
        char *fdata = read_file(out, &flen);
        char hex[65];
        if (!fdata) {
            unlink(out); free(out); json_free(info);
            http_send_json(req, res, 500, json_err_obj("Could not read firmware"));
            return 0;
        }
        sha256_hex((const unsigned char *)fdata, flen, hex);
        free(fdata);
        if (!str_ieq(hex, sha)) {
            unlink(out); free(out); json_free(info);
            http_send_json(req, res, 500, json_err_obj("Firmware checksum mismatch"));
            return 0;
        }
    }
    jval *o = json_ok();
    json_obj_setint(o, "size", (long long)st.st_size);
    free(out);
    json_free(info);
    http_send_json(req, res, 200, o);
    return 0;
}

int h_oui_download(http_req *req, http_res *res)
{
    if (!is_mock())
        if (fork() == 0) {
            run_q("wget -q -T 30 -O /tmp/ouis.new https://downloads.hak5.org/ouis 2>/dev/null && "
                  "mv /tmp/ouis.new /etc/pineapple/ouis");
            _exit(0);
        }
    http_send_json(req, res, 200, json_ok());
    return 0;
}
