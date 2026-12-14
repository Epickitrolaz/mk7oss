/* api_pineap.c - PineAP handlers
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "app.h"

#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>

static const struct {
    const char *key;
    const char *uci;
    const char *def;
} pineap_keys[] = {
    {"autostart", "autostart", "1"},
    {"karma", "karma", "0"},
    {"beacon_interval", "beacon_interval", "NORMAL"},
    {"beacon_response_interval", "beacon_response_interval", "NORMAL"},
    {"beacon_responses", "beacon_responses", "0"},
    {"capture_ssids", "capture_ssids", "0"},
    {"broadcast_ssid_pool", "broadcast_ssid_pool", "0"},
    {"broadcast_ssid_pool_random", "broadcast_ssid_pool_random", "0"},
    {"logging", "logging", "0"},
    {"mac_filter", "mac_filter", "black"},
    {"ssid_filter", "ssid_filter", "black"},
    {"ap_channel", "ap_channel", "11"},
    {"pineap_mac", "pineap_mac", ""},
    {"target_mac", "target_mac", "FF:FF:FF:FF:FF:FF"},
    {"pineap_interface", "pineap_interface", "wlan1mon"},
    {"recon_db_path", "recon_db_path", "/root/recon.db"},
    {"hostapd_db_path", "hostapd_db_path", "/root/log.db"},
    {"ssid_db_path", "ssid_db_path", "/etc/pineapple/pineapple.db"},
    {"filters_db_path", "filters_db_path", "/etc/pineapple/filters.db"},
    {"handshakes_path", "handshakes_path", "/root/handshakes/"},
    {"connect_notifications", "connect_notifications", "0"},
    {"disconnect_notifications", "disconnect_notifications", "0"},
    {"auto_ssid_filter", "auto_ssid_filter", "0"},
    {"auto_mac_filter", "auto_mac_filter", "0"},
    {"evil_ap_handshakes", "evil_ap_handshakes", "1"},
};

static int bool_key(const char *k)
{
    return !strcmp(k, "autostart") || !strcmp(k, "karma") ||
           !strcmp(k, "beacon_responses") || !strcmp(k, "capture_ssids") ||
           !strcmp(k, "broadcast_ssid_pool") || !strcmp(k, "broadcast_ssid_pool_random") ||
           !strcmp(k, "logging") || !strcmp(k, "connect_notifications") ||
           !strcmp(k, "disconnect_notifications") || !strcmp(k, "auto_ssid_filter") ||
           !strcmp(k, "auto_mac_filter") || !strcmp(k, "evil_ap_handshakes");
}

static char *mode_get(void)
{
    char *m = read_file(rooted("/etc/pineapple/pineap_mode"), NULL);
    char *t = m ? str_trim(m) : NULL;
    char *r = xstrdup((t && *t) ? t : "advanced");
    free(m);
    return r;
}

static void mode_set(const char *m)
{
    char *p = xstrdup(rooted("/etc/pineapple/pineap_mode"));
    write_file(p, m, strlen(m));
    free(p);
}

static char *pineap_setting(const char *key)
{
    uci_package *p = uci_load("pineap");
    const char *v = NULL;
    for (size_t i = 0; i < sizeof(pineap_keys)/sizeof(pineap_keys[0]); i++)
        if (!strcmp(pineap_keys[i].key, key)) {
            v = uci_get(p, "@config[0]", pineap_keys[i].uci);
            break;
        }
    char *r = xstrdup(v ? v : "");
    uci_free(p);
    return r;
}

static void pineap_settings_json(jval *o)
{
    for (size_t i = 0; i < sizeof(pineap_keys)/sizeof(pineap_keys[0]); i++) {
        char *v = pineap_setting(pineap_keys[i].key);
        if (bool_key(pineap_keys[i].key))
            json_obj_setbool(o, pineap_keys[i].key,
                             str_ieq(v, "1") || str_ieq(v, "true") || str_ieq(v, "on") || str_ieq(v, "yes"));
        else
            json_obj_setstr(o, pineap_keys[i].key, *v ? v : pineap_keys[i].def);
        free(v);
    }
}

static char *ssid_decode(const char *s)
{
    if (!s) return NULL;
    size_t n = strlen(s);
    if (n >= 4 && n % 4 == 0) {
        size_t dl = 0;
        unsigned char *d = b64_decode(s, &dl);
        if (d && dl > 0) {
            int printable = 1;
            for (size_t i = 0; i < dl; i++)
                if (d[i] < 0x20 || d[i] > 0x7e) { printable = 0; break; }
            if (printable) {
                char *r = xstrndup((char *)d, dl);
                free(d);
                return r;
            }
        }
        free(d);
    }
    return xstrdup(s);
}

int h_pineap_settings(http_req *req, http_res *res)
{
    if (!strcmp(req->method, "GET")) {
        jval *o = json_obj();
        char *mode = mode_get();
        json_obj_setstr(o, "mode", mode);
        free(mode);
        jval *s = json_obj();
        pineap_settings_json(s);
        char *autostart = pineap_setting("autostart");
        json_obj_setbool(s, "autostartPineAP", str_ieq(autostart, "1"));
        free(autostart);
        json_obj_setbool(s, "enablePineAP", pineap_running());
        json_obj_setbool(s, "armedPineAP", pineap_running());
        json_obj_set(o, "settings", s);
        http_send_json(req, res, 200, o);
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    const char *mode = json_gets(body, "mode", NULL);
    if (mode) mode_set(mode);
    jval *s = json_get(body, "settings");
    uci_package *p = uci_load("pineap");
    for (size_t i = 0; i < sizeof(pineap_keys)/sizeof(pineap_keys[0]); i++) {
        const char *k = pineap_keys[i].key;
        if (s && json_get(s, k)) {
            if (bool_key(k)) {
                char *old = pineap_setting(k);
                int v = json_getb(s, k, str_ieq(old, "1"));
                uci_setb(p, "@config[0]", pineap_keys[i].uci, v);
                free(old);
            } else {
                const char *v = json_gets(s, k, NULL);
                if (v) uci_set(p, "@config[0]", pineap_keys[i].uci, v);
            }
        }
    }
    if (s && json_get(s, "autostartPineAP"))
        uci_setb(p, "@config[0]", "autostart", json_getb(s, "autostartPineAP", 1));
    if (s && json_get(s, "enablePineAP")) {
        int en = json_getb(s, "enablePineAP", 0);
        if (en) pineap_start(); else pineap_stop();
    }
    p->dirty = 1;
    uci_save(p);
    uci_free(p);
    pineap_notify_config();
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_pineap_summary(http_req *req, http_res *res)
{
    uci_package *w = uci_load("wireless");
    int openEnabled = 0, wpaEnabled = 0, entEnabled = 0;
    for (uci_section *s = w->sections; s; s = s->next) {
        if (!str_eq(s->type, "wifi-iface")) continue;
        const char *in = uci_sec_get(s, "ifname");
        if (!in) continue;
        int disabled = uci_sec_get(s, "disabled") && atoi(uci_sec_get(s, "disabled"));
        if (!strcmp(in, "wlan0")) openEnabled = !disabled;
        else if (!strcmp(in, "wlan0-3")) wpaEnabled = !disabled;
        else if (!strcmp(in, "wlan0-2")) entEnabled = !disabled;
    }
    uci_free(w);
    char **cl = NULL;
    int ncl = 0;
    store_filter_list("mac", &cl, &ncl);
    for (int i = 0; i < ncl; i++) free(cl[i]);
    free(cl);
    char **sl = NULL;
    int nsl = 0;
    store_filter_list("ssid", &sl, &nsl);
    for (int i = 0; i < nsl; i++) free(sl[i]);
    free(sl);
    char *karma = pineap_setting("karma");
    char *mfmode = pineap_setting("mac_filter");
    char *sfmode = pineap_setting("ssid_filter");
    jval *o = json_obj();
    json_obj_setstr(o, "karmaNetwork", str_ieq(karma, "1") ? "on" : "off");
    json_obj_setbool(o, "openVisible", openEnabled);
    json_obj_setbool(o, "wpaEnabled", wpaEnabled);
    json_obj_setbool(o, "enterpriseEnabled", entEnabled);
    json_obj_setstr(o, "ssidFilterMode", str_ieq(sfmode, "white") ? "allow" : "deny");
    json_obj_setstr(o, "clientFilterMode", str_ieq(mfmode, "white") ? "allow" : "deny");
    json_obj_setint(o, "ssidFilterLen", nsl);
    json_obj_setint(o, "clientFilterLen", ncl);
    free(karma); free(mfmode); free(sfmode);
    http_send_json(req, res, 200, o);
    return 0;
}

int h_pineap_ssids(http_req *req, http_res *res)
{
    if (!strcmp(req->method, "GET")) {
        char **v = NULL;
        int n = 0;
        store_ssid_list(&v, &n);
        buf_t b; buf_init(&b);
        for (int i = 0; i < n; i++) {
            if (i) buf_addc(&b, '\n');
            buf_adds(&b, v[i]);
            free(v[i]);
        }
        free(v);
        jval *o = json_obj();
        json_obj_setstr(o, "ssids", b.data ? b.data : "");
        buf_free(&b);
        http_send_json(req, res, 200, o);
        return 0;
    }
    if (!strcmp(req->method, "DELETE")) {
        store_ssid_clear();
        char *r = pineap_request("clear_ssids", json_obj());
        free(r);
        http_send_json(req, res, 200, json_ok());
        return 0;
    }
    http_send_json(req, res, 405, json_err_obj("method is not allowed"));
    return 0;
}

int h_pineap_ssid(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    const char *raw = body ? json_gets(body, "ssid", NULL) : NULL;
    if (!raw) { json_free(body); http_send_json(req, res, 400, json_err_obj("No SSID")); return 0; }
    char *ssid = ssid_decode(raw);
    if (!ssid || !*ssid) {
        free(ssid); json_free(body);
        http_send_json(req, res, 400, json_err_obj("Invalid SSID"));
        return 0;
    }
    int rc;
    if (!strcmp(req->method, "DELETE")) {
        rc = store_ssid_del(ssid);
        jval *a = json_obj(); json_obj_setstr(a, "ssid", ssid);
        char *r = pineap_request("del_ssid", a);
        free(r);
    } else {
        rc = store_ssid_add(ssid, 1);
        jval *a = json_obj(); json_obj_setstr(a, "ssid", ssid);
        char *r = pineap_request("add_ssid", a);
        free(r);
    }
    free(ssid);
    json_free(body);
    if (rc) http_send_json(req, res, 500, json_err_obj("Database error"));
    else http_send_json(req, res, 200, json_ok());
    return 0;
}

static int filter_endpoint(http_req *req, http_res *res, const char *kind)
{
    if (!strcmp(req->method, "GET")) {
        char **v = NULL;
        int n = 0;
        store_filter_list(kind, &v, &n);
        buf_t b; buf_init(&b);
        for (int i = 0; i < n; i++) {
            if (i) buf_addc(&b, '\n');
            buf_adds(&b, v[i]);
            free(v[i]);
        }
        free(v);
        jval *o = json_str(b.data ? b.data : "");
        buf_free(&b);
        http_send_json(req, res, 200, o);
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    const char *val = body ? json_gets(body, str_eq(kind, "mac") ? "mac" : "ssid", "") : "";
    if (!strcmp(req->method, "DELETE")) {
        store_filter_del(kind, val);
        jval *a = json_obj();
        json_obj_setstr(a, str_eq(kind, "mac") ? "mac" : "ssid", val);
        char *r = pineap_request("del_filter", a);
        free(r);
    } else if (!strcmp(req->method, "PUT")) {
        if (!val || !*val) store_filter_clear(kind);
        else store_filter_add(kind, val);
        jval *a = json_obj();
        json_obj_setstr(a, str_eq(kind, "mac") ? "mac" : "ssid", val);
        char *r = pineap_request("add_filter", a);
        free(r);
    }
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_pineap_filter_list(http_req *req, http_res *res)
{
    const char *kind = strstr(req->path, "/filters/client/") ? "mac" : "ssid";
    return filter_endpoint(req, res, kind);
}

int h_pineap_filter_mode(http_req *req, http_res *res)
{
    const char *kind = strstr(req->path, "/filters/client/") ? "mac" : "ssid";
    if (!strcmp(req->method, "GET")) {
        char *v = pineap_setting(str_eq(kind, "mac") ? "mac_filter" : "ssid_filter");
        jval *o = json_obj();
        json_obj_setstr(o, "mode", str_ieq(v, "white") ? "allow" : "deny");
        free(v);
        http_send_json(req, res, 200, o);
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    const char *mode = body ? json_gets(body, "mode", "deny") : "deny";
    uci_put("pineap", "@config[0]", str_eq(kind, "mac") ? "mac_filter" : "ssid_filter",
            str_eq(mode, "allow") ? "white" : "black");
    json_free(body);
    pineap_notify_config();
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_pineap_clients(http_req *req, http_res *res)
{
    char *r = pineap_request("clients", NULL);
    if (!r) { http_send_json(req, res, 200, json_null()); return 0; }
    jval *v = json_parse_str(r);
    free(r);
    if (!v) { http_send_json(req, res, 200, json_null()); return 0; }
    jval *arr = json_get(v, "clients");
    char *s = arr ? json_dump(arr) : json_dump(v);
    json_free(v);
    jval *out = json_parse_str(s);
    free(s);
    if (out && out->t == JARR && json_len(out) == 0) { json_free(out); out = json_null(); }
    http_send_json(req, res, 200, out ? out : json_null());
    return 0;
}

int h_pineap_clients_count(http_req *req, http_res *res)
{
    char *r = pineap_request("clients", NULL);
    int n = 0;
    if (r) {
        jval *v = json_parse_str(r);
        if (v) {
            jval *c = json_get(v, "clients");
            if (c) n = (int)json_len(c);
            json_free(v);
        }
        free(r);
    }
    char buf[32];
    snprintf(buf, sizeof buf, "%d", n);
    http_send_json(req, res, 200, json_str(buf));
    return 0;
}

int h_pineap_client_kick(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    const char *mac = body ? json_gets(body, "mac", NULL) : NULL;
    if (!mac) {
        if (body && json_get(body, "client_mac")) mac = json_gets(body, "client_mac", NULL);
    }
    jval *a = json_obj();
    json_obj_setstr(a, "mac", mac ? mac : "");
    char *r = pineap_request("kick_client", a);
    free(r);
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_pineap_previousclients(http_req *req, http_res *res)
{
    char **m = NULL, **s = NULL;
    int n = 0;
    store_prevclient_list(&m, &s, &n);
    if (n == 0) { free(m); free(s); http_send_json(req, res, 200, json_null()); return 0; }
    jval *arr = json_arr();
    for (int i = 0; i < n; i++) {
        jval *o = json_obj();
        json_obj_setstr(o, "mac", m[i]);
        json_obj_setstr(o, "ssid", s[i]);
        json_arr_add(arr, o);
        free(m[i]); free(s[i]);
    }
    free(m); free(s);
    http_send_json(req, res, 200, arr);
    return 0;
}

int h_pineap_previousclients_remove(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    const char *mac = body ? json_gets(body, "mac", "") : "";
    if (mac && *mac) store_prevclient_del(mac);
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

static const char *handshake_dir(void)
{
    static char dir[PATH_MAX];
    char *p = pineap_setting("handshakes_path");
    snprintf(dir, sizeof(dir), "%s", (p && *p) ? p : MK7_HANDSHAKES);
    free(p);
    return dir;
}

int h_pineap_handshakes(http_req *req, http_res *res)
{
    const char *dir = handshake_dir();
    DIR *d = opendir(rooted(dir));
    jval *arr = json_arr();
    if (d) {
        struct dirent *de;
        while ((de = readdir(d))) {
            if (de->d_name[0] == '.') continue;
            const char *ext = strrchr(de->d_name, '.');
            if (!ext) continue;
            if (strcmp(ext, ".pcap") && strcmp(ext, ".22000") && strcmp(ext, ".cap")) continue;
            char *full = path_join(dir, de->d_name);
            jval *o = json_obj();
            char bssid[32] = "", client[32] = "";
            /* <bssid>_<ssid>.pcap, with a <file>.json sidecar when we wrote it */
            sscanf(de->d_name, "%31[^_]", bssid);
            char *meta = xasprintf("%s.json", full);
            size_t mlen = 0;
            char *mdata = read_file(rooted(meta), &mlen);
            free(meta);
            int part_mask = 15;
            const char *type = "full";
            if (mdata) {
                jval *m = json_parse_str(mdata);
                if (m) {
                    snprintf(client, sizeof(client), "%s", json_gets(m, "client", ""));
                    part_mask = (int)json_geti(m, "part_mask", 15);
                    type = json_gets(m, "type", "full");
                    json_free(m);
                }
                free(mdata);
            }
            json_obj_setstr(o, "mac", bssid);
            json_obj_setstr(o, "client", client);
            json_obj_setstr(o, "bssid", bssid);
            json_obj_setstr(o, "type", type);
            json_obj_setint(o, "part_mask", part_mask);
            json_obj_setstr(o, "extension", ext + 1);
            json_obj_setstr(o, "filename", de->d_name);
            json_obj_setstr(o, "location", full);
            json_obj_setint(o, "size", file_size(rooted(full)));
            free(full);
            json_arr_add(arr, o);
        }
        closedir(d);
    }
    jval *o = json_obj();
    if (json_len(arr) == 0) json_obj_set(o, "handshakes", json_null());
    else json_obj_set(o, "handshakes", arr);
    http_send_json(req, res, 200, o);
    return 0;
}

int h_pineap_handshake_start(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    jval *a = json_obj();
    const char *keys[] = {"bssid", "ssid", "channel", "client", "mac"};
    for (int i = 0; i < 5; i++) {
        jval *v = json_get(body, keys[i]);
        if (v) json_obj_set(a, keys[i], json_parse_str(json_dump(v)));
    }
    char *r = pineap_request("handshake_start", a);
    free(r);
    json_free(body);
    notify("PineAP", 4, "Started Handshake Capture");
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_pineap_handshake_stop(http_req *req, http_res *res)
{
    char *r = pineap_request("handshake_stop", json_obj());
    free(r);
    notify("PineAP", 4, "Stopped Handshake Capture");
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_pineap_handshake_check(http_req *req, http_res *res)
{
    char *r = pineap_request("handshake_status", NULL);
    jval *o = json_obj();
    int running = 0;
    char bssid[32] = "";
    if (r) {
        jval *v = json_parse_str(r);
        if (v) {
            running = json_getb(v, "captureRunning", 0);
            snprintf(bssid, sizeof(bssid), "%s", json_gets(v, "bssid", ""));
            json_free(v);
        }
        free(r);
    }
    json_obj_setbool(o, "captureRunning", running);
    json_obj_setstr(o, "bssid", bssid);
    http_send_json(req, res, 200, o);
    return 0;
}

int h_pineap_handshake_delete(http_req *req, http_res *res)
{
    const char *dir = handshake_dir();
    jval *body = json_parse(req->body, req->body_len);
    const char *file = body ? json_gets(body, "filename", json_gets(body, "location", NULL)) : NULL;
    if (file && *file) {
        char *full;
        if (file[0] == '/') full = xstrdup(rooted(file));
        else full = xstrdup(rooted(path_join(dir, file)));
        unlink(full);
        free(full);
    } else {
        DIR *d = opendir(rooted(dir));
        if (d) {
            struct dirent *de;
            while ((de = readdir(d))) {
                if (de->d_name[0] == '.') continue;
                char *full = xstrdup(rooted(path_join(dir, de->d_name)));
                unlink(full);
                free(full);
            }
            closedir(d);
        }
    }
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_pineap_handshake_location(http_req *req, http_res *res)
{
    if (!strcmp(req->method, "GET")) {
        jval *o = json_obj();
        json_obj_setstr(o, "location", handshake_dir());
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
    uci_put("pineap", "@config[0]", "handshakes_path", loc);
    if (!is_mock()) mkdir_p(rooted(loc), 0755);
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_pineap_deauth_ap(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    jval *a = json_obj();
    jval *v = json_get(body, "bssid");
    if (v) json_obj_setstr(a, "bssid", json_gets(body, "bssid", ""));
    json_obj_setint(a, "channel", json_geti(body, "channel", 1));
    json_obj_setint(a, "multiplier", json_geti(body, "multiplier", 5));
    jval *cl = json_get(body, "clients");
    if (cl) json_obj_set(a, "clients", json_parse_str(json_dump(cl)));
    char *r = pineap_request("deauth_ap", a);
    free(r);
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_pineap_deauth_client(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    jval *a = json_obj();
    json_obj_setstr(a, "bssid", json_gets(body, "bssid", ""));
    json_obj_setstr(a, "mac", json_gets(body, "mac", ""));
    json_obj_setint(a, "channel", json_geti(body, "channel", 1));
    json_obj_setint(a, "multiplier", json_geti(body, "multiplier", 5));
    char *r = pineap_request("deauth_client", a);
    free(r);
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

/* ---------------- enterprise ---------------- */
static const char *ent_settings_file(void)
{
    return rooted("/etc/pineapple/enterprise.json");
}

int h_pineap_enterprise(http_req *req, http_res *res)
{
    if (str_endswith(req->path, "settings5")) {
        http_send_json(req, res, 500, json_err_obj("Not valid on this platform"));
        return 0;
    }
    if (!strcmp(req->method, "GET")) {
        size_t len = 0;
        char *data = read_file(ent_settings_file(), &len);
        jval *o = data ? json_parse_str(data) : NULL;
        free(data);
        if (!o) {
            o = json_obj();
            json_obj_setbool(o, "enabled", 0);
            json_obj_setbool(o, "associations", 0);
            json_obj_setstr(o, "ssid", "PineAP_Enterprise");
            json_obj_setstr(o, "bssid", "00:11:22:33:44:55");
            json_obj_setstr(o, "type", "wpa2+ccmp");
            json_obj_setstr(o, "downgrade", "DISABLED");
        }
        http_send_json(req, res, 200, o);
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    char *s = json_dump(body);
    write_file(ent_settings_file(), s, strlen(s));
    free(s);
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_pineap_enterprise_cert(http_req *req, http_res *res)
{
    const char *cert = rooted("/etc/pineapple/enterprise_cert.pem");
    if (!strcmp(req->method, "GET")) {
        jval *o = json_obj();
        json_obj_setbool(o, "installed", file_exists(cert));
        json_obj_setbool(o, "generating", file_exists(rooted("/tmp/mk7cert.pending")));
        http_send_json(req, res, 200, o);
        return 0;
    }
    unlink(cert);
    unlink(rooted("/etc/pineapple/enterprise_key.pem"));
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_pineap_enterprise_data(http_req *req, http_res *res)
{
    if (!strcmp(req->method, "GET")) {
        http_send_json(req, res, 200, json_null());
        return 0;
    }
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_pineap_enterprise_generatecert(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    (void)body;
    json_free(body);
    if (!is_mock()) {
        char *pending = xstrdup(rooted("/tmp/mk7cert.pending"));
        write_file(pending, "", 0);
        if (fork() == 0) {
            run_q("cd /etc/pineapple && "
                  "/usr/sbin/px5g selfsigned -days 3650 -newkey rsa:2048 "
                  "-keyout enterprise_key.pem -out enterprise_cert.pem "
                  "-subj /CN=PineAPEnterprise >/dev/null 2>&1; "
                  "sleep 5");
            unlink(pending);
            _exit(0);
        }
        free(pending);
    }
    http_send_json(req, res, 200, json_ok());
    return 0;
}
