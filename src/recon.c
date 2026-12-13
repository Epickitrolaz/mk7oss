/* recon.c - 802.11 recon scan engine
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "app.h"
#include "wifi.h"

#include <errno.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>

static pthread_t g_th;
static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;
static int g_running, g_stop_req;
static int g_scan_id = 0, g_duration, g_band, g_continuous, g_auto_hs, g_percent;
static long long g_started;
static char g_iface[32] = "wlan1mon";
static int g_hs_running;
static char g_hs_bssid[32];

static const int chan_24[] = {1,2,3,4,5,6,7,8,9,10,11,12,13};
static const int chan_5[]  = {36,40,44,48,52,56,60,64,100,104,108,112,116,
                              120,124,128,132,136,140,144,149,153,157,161,165};

static int hop_channels(int band, int *out, int max)
{
    int n = 0;
    if (band == 0 || band == 2)
        for (size_t i = 0; i < sizeof(chan_24)/sizeof(chan_24[0]) && n < max; i++)
            out[n++] = chan_24[i];
    if (band == 1 || band == 2)
        for (size_t i = 0; i < sizeof(chan_5)/sizeof(chan_5[0]) && n < max; i++)
            out[n++] = chan_5[i];
    return n;
}

static int ensure_monitor(const char *iface)
{
    if (if_nametoindex(iface)) return 0;
    char base[32];
    snprintf(base, sizeof(base), "%s", iface);
    size_t l = strlen(base);
    if (l > 3 && !strcmp(base + l - 3, "mon")) base[l - 3] = 0;
    char *cmd = xasprintf("iw dev %s interface add %s type monitor 2>/dev/null || "
                          "iw phy $(iw dev %s info 2>/dev/null | awk '/wiphy/{print \"phy\"$2}') "
                          "interface add %s type monitor 2>/dev/null",
                          base, iface, base, iface);
    int rc = run_shell_quiet(cmd);
    free(cmd);
    cmd = xasprintf("ifconfig %s up 2>/dev/null", iface);
    run_shell_quiet(cmd);
    free(cmd);
    return rc;
}

static void pcap_header(FILE *f)
{
    unsigned char h[24] = {0xd4,0xc3,0xb2,0xa1, 2,0, 4,0, 0,0,0,0, 0,0,0,0,
                           0xff,0xff, 0x7f,0x00, 0,0,0,0};
    fwrite(h, 1, sizeof(h), f);
}

static void pcap_packet(FILE *f, const unsigned char *buf, size_t len)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    unsigned char rec[16];
    uint32_t s = (uint32_t)tv.tv_sec, us = (uint32_t)tv.tv_usec, incl = (uint32_t)len;
    memcpy(rec, &s, 4); memcpy(rec + 4, &us, 4);
    memcpy(rec + 8, &incl, 4); memcpy(rec + 12, &incl, 4);
    fwrite(rec, 1, 16, f);
    fwrite(buf, 1, len, f);
    fflush(f);
}

static void *scan_thread(void *arg)
{
    (void)arg;
    const char *iface;
    pthread_mutex_lock(&g_mtx);
    iface = g_iface;
    pthread_mutex_unlock(&g_mtx);

    if (!is_mock()) {
        ensure_monitor(iface);
        char *up = xasprintf("ifconfig %s up 2>/dev/null", iface);
        run_shell_quiet(up);
        free(up);
    }
    int fd = -1;
    if (!is_mock()) fd = wifi_open_monitor(iface);
    if (fd < 0) LOGW("recon: cannot open monitor %s", iface);
    int channels[64];
    int nch = hop_channels(g_band, channels, 64);
    if (!nch) { channels[0] = 1; nch = 1; }

    if (!is_mock() && nch) wifi_set_channel(iface, channels[0]);
    long long start = now_ms();
    long long deadline = g_duration > 0 ? start + (long long)g_duration * 1000 : 0;
    int frames = 0, beacons = 0;
    int hop = 0;
    long long last_hop = 0, last_progress = 0, last_counts = 0, last_hs_start = 0;
    int aps = 0, clients = 0;
    int pcap_fd = -1; /* unused */

    while (!g_stop_req) {
        long long now = now_ms();
        if (deadline && now > deadline) break;
        if (!is_mock() && now - last_hop > 280) {
            last_hop = now;
            wifi_set_channel(iface, channels[hop++ % nch]);
        }
        if (now - last_progress > 1000) {
            last_progress = now;
            long long el = now - start;
            pthread_mutex_lock(&g_mtx);
            if (g_duration > 0) {
                int pct = (int)(el * 100 / ((long long)g_duration * 1000));
                g_percent = pct > 100 ? 100 : pct;
            } else {
                g_percent = (int)((el / 1000) % 100);
            }
            pthread_mutex_unlock(&g_mtx);
        }
        if (now - last_counts > 2500) {
            last_counts = now;
            LOGI("recon: %d frames, %d beacons, %d APs, %d clients (ch %d)", frames, beacons, aps, clients, channels[hop % nch]);
            store_recon_counts(g_scan_id, &aps, &clients);
            recon_scan s;
            if (store_scan_get(g_scan_id, &s) == 0) {
                s.aps = aps; s.clients = clients;
                store_scan_update(&s);
            }
        }
        if (!fd) {
            struct timespec ts = {0, 100 * 1000 * 1000};
            nanosleep(&ts, NULL);
            continue;
        }
        unsigned char buf[8192];
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) continue;
            break;
        }
        frames++;
        wifi_frame f;
        if (wifi_parse(buf, (size_t)n, &f)) continue;
        if (f.type == 0 && (f.subtype == 8 || f.subtype == 5)) {
            beacons++;
            char bssid[18];
            wifi_mac_str(f.addr3, bssid);
            if (!strcmp(bssid, "00:00:00:00:00:00") || !strcmp(bssid, "ff:ff:ff:ff:ff:ff"))
                continue;
            store_recon_ap(g_scan_id, f.ssid, bssid, f.encryption, f.hidden,
                           f.channel, f.signal, f.wps, f.mfp, 1);
            /* vendor-specific tags for the AP details view */
            int have_clients = 0;
            store_recon_counts(g_scan_id, &aps, &clients);
            have_clients = clients;
            if (g_auto_hs && have_clients && !g_hs_running && now - last_hs_start > 15000) {
                last_hs_start = now;
                jval *a = json_obj();
                json_obj_setstr(a, "bssid", bssid);
                json_obj_setstr(a, "ssid", f.ssid);
                json_obj_setint(a, "channel", f.channel);
                char *r = pineap_request("handshake_start", a);
                free(r);
            }
        } else if (f.type == 0 && (f.subtype == 4 || f.subtype == 2 || f.subtype == 0)) {
            char mac[18], bssid[18];
            wifi_mac_str(f.addr2, mac);
            wifi_mac_str(f.addr3, bssid);
            if (!strcmp(mac, "00:00:00:00:00:00")) continue;
            int broadcast = !f.has_ssid || f.ssid_len == 0;
            int direct = !broadcast;
            if (f.subtype == 4 || f.subtype == 0) {
                store_recon_client(g_scan_id, mac, bssid, f.ssid, 0, 1, f.signal);
                store_prevclient_add(mac, f.ssid);
            } else if (direct) {
                store_recon_client(g_scan_id, mac, "", f.ssid, 0, 1, f.signal);
                store_prevclient_add(mac, f.ssid);
                if (f.has_ssid && f.ssid_len > 0)
                    store_ssid_add(f.ssid, 0);
            } else {
                store_recon_client(g_scan_id, mac, "", "", 1, 0, f.signal);
            }
        } else if (f.type == 2) {
            if (f.has_eapol && g_hs_running) {
                char bssid[18];
                wifi_mac_str(f.addr3, bssid);
                if (str_eq(bssid, g_hs_bssid)) {
                    /* capture is handled by pineapd; nothing to do here */
                }
            }
            char mac[18];
            wifi_mac_str(f.addr2, mac);
            if (strcmp(mac, "00:00:00:00:00:00"))
                store_recon_client(g_scan_id, mac, "", "", 0, 1, f.signal);
        }
    }
    if (fd >= 0) close(fd);
    store_recon_counts(g_scan_id, &aps, &clients);
    recon_scan s;
    if (store_scan_get(g_scan_id, &s) == 0) {
        s.stopped = now_sec();
        s.aps = aps; s.clients = clients;
        store_scan_update(&s);
    }
    pthread_mutex_lock(&g_mtx);
    g_running = 0;
    g_percent = 0;
    pthread_mutex_unlock(&g_mtx);
    LOGI("recon scan %d finished: %d APs, %d clients", g_scan_id, aps, clients);
    return NULL;
}

int recon_init(void) { return 0; }
int recon_running(void)
{
    int r;
    pthread_mutex_lock(&g_mtx);
    r = g_running;
    pthread_mutex_unlock(&g_mtx);
    return r;
}

int recon_start(jval *settings, char *err, size_t errlen)
{
    if (recon_running()) { snprintf(err, errlen, "Scan already running"); return -1; }
    int duration = (int)json_geti(settings, "scan_time", 30);
    if (json_get(settings, "scanDuration"))
        duration = (int)json_geti(settings, "scanDuration", 30);
    int band = (int)json_geti(settings, "band", 0);
    const char *bands = json_gets(settings, "band", NULL);
    if (bands) band = atoi(bands);
    int auto_hs = json_getb(settings, "autoHandshake", 0);
    int continuous = duration == 0;
    char *iface = uci_str("pineap", "@config[0]", "pineap_interface");
    if (!iface || !*iface) { free(iface); iface = xstrdup("wlan1mon"); }
    if (!is_mock() && !if_nametoindex(iface)) {
        /* fall back to the first monitor interface present */
        const char *cands[] = {"wlan1mon", "wlan2mon", "mon0", NULL};
        for (int i = 0; cands[i]; i++)
            if (if_nametoindex(cands[i])) { free(iface); iface = xstrdup(cands[i]); break; }
    }
    recon_scan s;
    memset(&s, 0, sizeof(s));
    char date[64];
    time_t t = now_sec();
    struct tm tm;
    gmtime_r(&t, &tm);
    strftime(date, sizeof(date), "%Y-%m-%dT%H:%M:%SZ", &tm);
    snprintf(s.name, sizeof(s.name), "%s", date);
    s.started = (long long)t;
    s.band = band;
    s.continuous = continuous;
    s.auto_handshake = auto_hs;
    int id = store_scan_add(&s);
    if (id < 0) { snprintf(err, errlen, "Could not create scan"); free(iface); return -1; }
    store_scan_set_current(id);
    pthread_mutex_lock(&g_mtx);
    g_scan_id = id;
    g_duration = duration;
    g_band = band;
    g_continuous = continuous;
    g_auto_hs = auto_hs;
    g_percent = 0;
    g_started = (long long)t;
    g_stop_req = 0;
    g_running = 1;
    snprintf(g_iface, sizeof(g_iface), "%s", iface);
    pthread_mutex_unlock(&g_mtx);
    free(iface);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024);
    if (pthread_create(&g_th, &attr, scan_thread, NULL)) {
        pthread_attr_destroy(&attr);
        pthread_mutex_lock(&g_mtx);
        g_running = 0;
        pthread_mutex_unlock(&g_mtx);
        snprintf(err, errlen, "Could not start scan thread");
        return -1;
    }
    pthread_attr_destroy(&attr);
    LOGI("recon scan %d started (duration=%d band=%d iface=%s)", id, duration, band, g_iface);
    return 0;
}

int recon_stop(char *err, size_t errlen)
{
    if (!recon_running()) { snprintf(err, errlen, "No scan is running"); return -1; }
    pthread_mutex_lock(&g_mtx);
    g_stop_req = 1;
    pthread_mutex_unlock(&g_mtx);
    pthread_join(g_th, NULL);
    return 0;
}

jval *recon_status(void)
{
    jval *o = json_obj();
    pthread_mutex_lock(&g_mtx);
    json_obj_setbool(o, "captureRunning", g_hs_running);
    json_obj_setbool(o, "scanRunning", g_running);
    json_obj_setbool(o, "continuous", g_continuous);
    json_obj_setint(o, "scanPercent", g_percent);
    json_obj_setint(o, "scanID", g_scan_id);
    json_obj_setint(o, "scanDuration", g_duration);
    json_obj_setint(o, "band", g_band);
    json_obj_setbool(o, "autoHandshake", g_auto_hs);
    pthread_mutex_unlock(&g_mtx);
    return o;
}

/* ---------------- API handlers ---------------- */
int h_recon_status(http_req *req, http_res *res)
{
    http_send_json(req, res, 200, recon_status());
    return 0;
}

int h_recon_start(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    char err[256] = "";
    if (recon_start(body, err, sizeof(err))) {
        json_free(body);
        http_send_json(req, res, 500, json_err_obj(err));
        return 0;
    }
    jval *o = json_obj();
    json_obj_setbool(o, "scanRunning", 1);
    json_obj_setint(o, "scanID", g_scan_id);
    json_obj_setint(o, "scanDuration", g_duration);
    json_obj_setint(o, "band", g_band);
    json_obj_setbool(o, "continuous", g_continuous);
    json_obj_setbool(o, "autoHandshake", g_auto_hs);
    json_free(body);
    http_send_json(req, res, 200, o);
    return 0;
}

int h_recon_stop(http_req *req, http_res *res)
{
    char err[128] = "";
    if (recon_stop(err, sizeof(err))) {
        http_send_json(req, res, 500, json_err_obj(err));
        return 0;
    }
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_recon_scans(http_req *req, http_res *res)
{
    recon_scan scans[100];
    int n = store_scan_list(scans, 100);
    if (n == 0) { http_send_json(req, res, 200, json_null()); return 0; }
    jval *arr = json_arr();
    for (int i = n - 1; i >= 0; i--) {
        jval *o = json_obj();
        json_obj_setint(o, "scan_id", scans[i].scan_id);
        json_obj_setstr(o, "date", scans[i].name);
        json_arr_add(arr, o);
    }
    http_send_json(req, res, 200, arr);
    return 0;
}

int h_recon_scan(http_req *req, http_res *res)
{
    int id = atoi(req->params[0]);
    const char *sub = req->nparams > 1 ? req->params[1] : "";
    if (!strcmp(req->method, "DELETE")) {
        store_scan_delete(id);
        http_send_json(req, res, 200, json_ok());
        return 0;
    }
    if (!strcmp(sub, "summary")) {
        jval *o = json_obj();
        store_recon_summary(id, o);
        http_send_json(req, res, 200, o);
        return 0;
    }
    if (!strcmp(sub, "ap") || !strcmp(sub, "client")) {
        jval *body = json_parse(req->body, req->body_len);
        const char *search = body ? json_gets(body, "search", "") : "";
        int page = (int)json_geti(body, "page", 0);
        int page_size = (int)json_geti(body, "pageSize", 10);
        const char *col = json_gets(body, "sortCol", "ssid");
        const char *dir = json_gets(body, "sortDir", "asc");
        jval *arr = json_arr();
        int total = 0;
        if (!strcmp(sub, "ap"))
            store_recon_ap_list(id, search, page, page_size, col, dir, arr, &total);
        else
            store_recon_client_list(id, search, page, page_size, col, dir, arr, &total);
        jval *o = json_obj();
        json_obj_setint(o, "totalLength", total);
        json_obj_set(o, !strcmp(sub, "ap") ? "aps" : "clients", arr);
        json_obj_setint(o, "page", page);
        json_free(body);
        http_send_json(req, res, 200, o);
        return 0;
    }
    if (!strcmp(sub, "download") && req->nparams > 2 && !strcmp(req->params[2], "json")) {
        jval *o = json_obj();
        store_recon_summary(id, o);
        jval *aps = json_arr(), *clients = json_arr();
        int total = 0;
        store_recon_ap_list(id, "", 0, 0, "last_seen", "desc", aps, &total);
        store_recon_client_list(id, "", 0, 0, "last_seen", "desc", clients, &total);
        json_obj_set(o, "aps", aps);
        json_obj_set(o, "clients", clients);
        http_send_json(req, res, 200, o);
        return 0;
    }
    if (!strcmp(req->method, "GET")) {
        recon_scan s;
        if (store_scan_get(id, &s) == 0) {
            jval *o = json_obj();
            json_obj_setint(o, "scan_id", s.scan_id);
            json_obj_setstr(o, "date", s.name);
            json_obj_setint(o, "aps", s.aps);
            json_obj_setint(o, "clients", s.clients);
            json_obj_setint(o, "band", s.band);
            http_send_json(req, res, 200, o);
        } else {
            http_send_json(req, res, 404, json_err_obj("Scan not found"));
        }
        return 0;
    }
    http_send_json(req, res, 404, json_err_obj("Not Found"));
    return 0;
}

int h_recon_capabilities(http_req *req, http_res *res)
{
    jval *o = json_obj();
    json_obj_setbool(o, "fiveGhz", 1);
    http_send_json(req, res, 200, o);
    return 0;
}

int h_recon_tags(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    int scan_id = (int)json_geti(body, "scan_id", 0);
    const char *bssid = json_gets(body, "bssid", "");
    jval *arr = json_arr();
    store_recon_tags(scan_id, bssid, arr);
    json_free(body);
    http_send_json(req, res, 200, arr);
    return 0;
}

int h_recon_location(http_req *req, http_res *res)
{
    if (!strcmp(req->method, "GET")) {
        jval *o = json_obj();
        char *loc = uci_str("pineap", "@config[0]", "recon_db_path");
        char *dir = xstrdup(loc ? loc : "/root/");
        char *slash = strrchr(dir, '/');
        if (slash && slash != dir) *slash = 0;
        json_obj_setstr(o, "location", dir);
        free(dir); free(loc);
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
    uci_put("pineap", "@config[0]", "recon_db_path", loc);
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

/* Diagnostic mode: print parsed management frames from a monitor interface. */
int sniff_main(const char *iface, int seconds)
{
    log_init("mk7sniff");
    ensure_monitor(iface);
    int fd = wifi_open_monitor(iface);
    if (fd < 0) { fprintf(stderr, "cannot open %s\n", iface); return 1; }
    printf("sniffing %s for %d seconds\n", iface, seconds);
    long long end = now_ms() + (long long)seconds * 1000;
    long long last = 0; int n = 0;
    while (now_ms() < end) {
        unsigned char buf[8192];
        ssize_t r = recv(fd, buf, sizeof(buf), 0);
        if (r <= 0) continue;
        wifi_frame f;
        if (wifi_parse(buf, (size_t)r, &f)) continue;
        n++;
        if (f.type == 0 && (f.subtype == 8 || f.subtype == 5 || f.subtype == 4)) {
            char mac[18]; wifi_mac_str(f.addr2, mac);
            printf("%s subtype=%d ssid='%s' bssid=%s ch=%d sig=%d enc=%llu\n",
                   f.subtype == 8 ? "beacon" : f.subtype == 5 ? "proberesp" : "probereq",
                   f.subtype, f.ssid, mac, f.channel, f.signal, f.encryption);
            fflush(stdout);
        }
        if (now_ms() - last > 2000) { last = now_ms(); printf("-- %d frames --\n", n); fflush(stdout); }
    }
    close(fd);
    return 0;
}
