/* sysutil.c - system, wifi and config helpers
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "app.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>

int is_mock(void) { return g_app.mock; }

jval *json_ok(void)
{
    jval *o = json_obj();
    json_obj_setbool(o, "success", 1);
    return o;
}

jval *json_err_obj(const char *msg)
{
    jval *o = json_obj();
    json_obj_setstr(o, "error", msg ? msg : "Error");
    return o;
}

char *uci_str(const char *conf, const char *sect, const char *opt)
{
    return uci_get_conf(conf, sect, opt);
}

int uci_bool(const char *conf, const char *sect, const char *opt, int def)
{
    uci_package *p = uci_load(conf);
    int v = uci_getb(p, sect, opt, def);
    uci_free(p);
    return v;
}

int uci_num_(const char *conf, const char *sect, const char *opt, int def)
{
    uci_package *p = uci_load(conf);
    int v = (int)uci_geti(p, sect, opt, def);
    uci_free(p);
    return v;
}

int uci_put(const char *conf, const char *sect, const char *opt, const char *val)
{
    return uci_set_conf(conf, sect, opt, val);
}

void uci_commit(const char *conf) { uci_commit_conf(conf); }

char *run_out(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char *cmd = NULL;
    int n = vasprintf(&cmd, fmt, ap);
    va_end(ap);
    if (n < 0) return xstrdup("");
    char *out = NULL;
    run_shell(cmd, &out, NULL, 30000);
    free(cmd);
    return out ? out : xstrdup("");
}

int run_q(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char *cmd = NULL;
    int n = vasprintf(&cmd, fmt, ap);
    va_end(ap);
    if (n < 0) return -1;
    int rc = run_shell_quiet(cmd);
    free(cmd);
    return rc;
}

jval *json_embed(const char *text)
{
    if (!text) return json_null();
    jval *v = json_parse_str(text);
    return v ? v : json_str(text);
}

int b64_field(jval *body, const char *key, char **out, size_t *len)
{
    const char *s = json_gets(body, key, NULL);
    if (!s) return -1;
    *out = (char *)b64_decode(s, len);
    return 0;
}

void notify(const char *module, int level, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char *msg = NULL;
    int n = vasprintf(&msg, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    store_notif_add(module, level, msg);
    free(msg);
}

char *sys_hostname(void)
{
    char *h = uci_str("system", "system", "hostname");
    if (!h || !*h) {
        free(h);
        char buf[256] = "";
        gethostname(buf, sizeof(buf) - 1);
        h = xstrdup(buf[0] ? buf : "mk7");
    }
    return h;
}

int sys_set_hostname(const char *name)
{
    if (!name || !*name) return -1;
    char *hn = xstrdup(name);
    for (char *p = hn; *p; p++)
        if (!isalnum((unsigned char)*p) && *p != '-' && *p != '.') *p = '-';
    uci_put("system", "system", "hostname", hn);
    if (!is_mock()) {
        run_q("hostname %s", hn);
        write_file(rooted("/proc/sys/kernel/hostname"), hn, strlen(hn));
    }
    free(hn);
    return 0;
}

long sys_uptime(void)
{
    char *s = read_file(rooted("/proc/uptime"), NULL);
    long up = s ? (long)atof(s) : 0;
    free(s);
    return up;
}

int sys_reboot(void)
{
    if (is_mock()) { LOGI("mock reboot"); return 0; }
    sync();
    run_q("reboot >/dev/null 2>&1 &");
    return 0;
}

int sys_shutdown(void)
{
    if (is_mock()) { LOGI("mock shutdown"); return 0; }
    sync();
    run_q("poweroff >/dev/null 2>&1 &");
    return 0;
}

char *sys_cpu_usage(void)
{
    static long long ptotal, pbusy;
    long long vals[8] = {0};
    char *line = NULL;
    size_t len = 0;
    FILE *f = fopen(rooted("/proc/stat"), "r");
    if (!f) return xstrdup("0%");
    if (getline(&line, &len, f) > 0)
        sscanf(line, "cpu %lld %lld %lld %lld %lld %lld %lld %lld",
               &vals[0], &vals[1], &vals[2], &vals[3], &vals[4], &vals[5], &vals[6], &vals[7]);
    fclose(f);
    free(line);
    long long total = 0, idle = vals[3] + vals[4];
    for (int i = 0; i < 8; i++) total += vals[i];
    if (ptotal == 0) {
        ptotal = total; pbusy = total - idle;
        return xstrdup("0.0%");
    }
    long long dt = total - ptotal, db = (total - idle) - pbusy;
    ptotal = total; pbusy = total - idle;
    double pct = dt > 0 ? (double)db * 100.0 / (double)dt : 0.0;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    return xasprintf("%.1f%%", pct);
}

char *sys_mem_usage(void)
{
    char *s = read_file(rooted("/proc/meminfo"), NULL);
    long total = 0, avail = 0;
    if (s) {
        char *p = strstr(s, "MemTotal:");
        if (p) total = atol(p + 9);
        p = strstr(s, "MemAvailable:");
        if (p) avail = atol(p + 13);
    }
    free(s);
    if (total <= 0) return xstrdup("0%");
    double pct = (double)(total - avail) * 100.0 / (double)total;
    return xasprintf("%.0f%%", pct);
}

int sys_wireless_apply(void)
{
    if (is_mock()) return 0;
    run_q("wifi reload >/dev/null 2>&1");
    return 0;
}

static int write_sysfs_str(const char *path, const char *value)
{
    char *rpath = xstrdup(rooted(path));
    int rc = write_file(rpath, value, strlen(value));
    if (rc < 0) {
        char *nl = xasprintf("%s\n", value);
        rc = write_file(rpath, nl, strlen(nl));
        free(nl);
    }
    free(rpath);
    return rc;
}

static void led_set_brightness(const char *color, const char *value)
{
    char *p = xasprintf("/sys/class/leds/%s:system/brightness", color);
    write_sysfs_str(p, value);
    free(p);
}

/* Return the trigger the kernel is actually using, e.g. "[heartbeat]". */
static char *led_active_trigger(const char *color)
{
    char *path = xasprintf("/sys/class/leds/%s:system/trigger", color);
    char *data = read_file(rooted(path), NULL);
    free(path);
    if (!data) return NULL;
    char *open = strchr(data, '[');
    char *close = open ? strchr(open, ']') : NULL;
    char *out = NULL;
    if (open && close) out = xstrndup(open + 1, (size_t)(close - open - 1));
    free(data);
    if (out && !strcmp(out, "none")) { free(out); out = xstrdup("off"); }
    return out;
}

int led_set(const char *color, const char *trigger)
{
    if (!color || !trigger) return -1;
    if (!is_mock()) {
        char *path = xasprintf("/sys/class/leds/%s:system/trigger", color);
        if (!strcmp(trigger, "off") || !strcmp(trigger, "none")) {
            /* "off" is not a trigger: disable it and clear brightness. */
            write_sysfs_str(path, "none");
            led_set_brightness(color, "0");
        } else if (!strcmp(trigger, "default-on")) {
            write_sysfs_str(path, "default-on");
            led_set_brightness(color, "255");
        } else {
            write_sysfs_str(path, trigger);
        }
        free(path);
    }
    char sect[64];
    snprintf(sect, sizeof(sect), "led_%s", color);
    uci_put("system", sect, "trigger", trigger);
    return 0;
}

char *led_get_all_json(void)
{
    uci_package *p = uci_load("system");
    jval *arr = json_arr();
    const char *colors[3] = {"blue", "green", "red"};
    const char *names[3] = {"Blue", "Green", "Red"};
    for (int i = 0; i < 3; i++) {
        char sect[64];
        snprintf(sect, sizeof(sect), "led_%s", colors[i]);
        char *active = is_mock() ? NULL : led_active_trigger(colors[i]);
        const char *trig = active ? active : uci_get(p, sect, "trigger");
        if (!trig) trig = i == 0 ? "default-on" : "off";
        jval *o = json_obj();
        json_obj_setstr(o, "id", colors[i]);
        json_obj_setstr(o, "name", names[i]);
        json_obj_setstr(o, "trigger", trig);
        json_obj_setstr(o, "device", "");
        json_obj_setstr(o, "mode", "");
        json_arr_add(arr, o);
        free(active);
    }
    uci_free(p);
    jval *root = json_obj();
    json_obj_set(root, "LEDs", arr);
    jval *ifs = json_obj();
    json_obj_setstr(ifs, "eth0", "USB-C");
    json_obj_setstr(ifs, "wlan0", "Open");
    json_obj_setstr(ifs, "wlan0-1", "Management");
    json_obj_setstr(ifs, "wlan0-2", "Evil Enterprise");
    json_obj_setstr(ifs, "wlan0-3", "Evil WPA");
    json_obj_setstr(ifs, "wlan1mon", "Recon");
    json_obj_setstr(ifs, "wlan2", "Wireless Client");
    json_obj_setstr(ifs, "wlan3mon", "External USB");
    json_obj_set(root, "Interfaces", ifs);
    char *s = json_dump(root);
    json_free(root);
    return s;
}

static uci_section *find_iface(uci_package *w, const char *ifname)
{
    for (uci_section *s = w->sections; s; s = s->next) {
        if (str_eq(s->type, "wifi-iface")) {
            const char *in = uci_sec_get(s, "ifname");
            if (in && str_eq(in, ifname)) return s;
        }
    }
    return NULL;
}

static const char *iface_for_which(const char *which)
{
    if (str_eq(which, "open")) return "wlan0";
    if (str_eq(which, "management")) return "wlan0-1";
    if (str_eq(which, "enterprise")) return "wlan0-2";
    if (str_eq(which, "wpa")) return "wlan0-3";
    if (str_eq(which, "open5")) return "wlan4";
    if (str_eq(which, "management5")) return "wlan4-1";
    if (str_eq(which, "enterprise5")) return "wlan4-2";
    if (str_eq(which, "wpa5")) return "wlan4-3";
    return NULL;
}

int wifi_ap_set(const char *which, jval *body, char *err, size_t errlen)
{
    const char *ifname = iface_for_which(which);
    if (!ifname) { snprintf(err, errlen, "Invalid interface"); return -1; }
    int is5 = str_endswith(which, "5");
    if (is5) { snprintf(err, errlen, "Not valid on this platform"); return -1; }

    uci_package *w = uci_load("wireless");
    uci_section *s = find_iface(w, ifname);
    if (!s) { snprintf(err, errlen, "No such interface"); uci_free(w); return -1; }

    const char *ssid = json_gets(body, "ssid", NULL);
    const char *bssid = json_gets(body, "bssid", NULL);
    const char *pass = json_gets(body, "password", NULL);
    const char *auth = json_gets(body, "auth", NULL);
    const char *country = json_gets(body, "country", NULL);

    char sect[128];
    snprintf(sect, sizeof(sect), "%s", s->name ? s->name : ifname);
    (void)sect;

    if (ssid) {
        if (strlen(ssid) < 1 || strlen(ssid) > 32) {
            snprintf(err, errlen, "Open ssid must be between 1 and 32 characters");
            uci_free(w);
            return -1;
        }
        uci_sec_set(s, "ssid", ssid);
    }
    if (bssid) uci_sec_set(s, "macaddr", bssid);
    if (pass) uci_sec_set(s, "key", pass);
    if (auth) uci_sec_set(s, "encryption", auth);
    if (json_get(body, "hidden")) uci_sec_setb(s, "hidden", json_getb(body, "hidden", 0));
    if (json_get(body, "enabled")) uci_sec_setb(s, "disabled", !json_getb(body, "enabled", 1));
    if (json_get(body, "disabled")) uci_sec_setb(s, "disabled", json_getb(body, "disabled", 0));
    if (country) {
        uci_set(w, "radio0", "country", country);
    }
    w->dirty = 1;
    uci_save(w);
    uci_free(w);

    /* the stock API enables the interface when settings are saved */
    if (!is_mock()) {
        run_q("ubus call network reload >/dev/null 2>&1");
        run_q("wifi reload >/dev/null 2>&1");
        if (json_get(body, "enabled") && json_getb(body, "enabled", 0))
            run_q("ifup %s >/dev/null 2>&1", ifname);
    }
    return 0;
}

char *wifi_ap_get(const char *which)
{
    const char *ifname = iface_for_which(which);
    if (!ifname) return xstrdup("{}");
    uci_package *w = uci_load("wireless");
    uci_section *s = find_iface(w, ifname);
    if (!s) { uci_free(w); return xstrdup("{}"); }
    char sect[128];
    snprintf(sect, sizeof(sect), "%s", s->name ? s->name : ifname);
    jval *o = json_obj();
    const char *ssid = uci_sec_get(s, "ssid");
    const char *mac = uci_sec_get(s, "macaddr");
    const char *enc = uci_sec_get(s, "encryption");
    const char *key = uci_sec_get(s, "key");
    json_obj_setstr(o, "ssid", ssid ? ssid : "");
    json_obj_setstr(o, "bssid", mac ? mac : "00:00:00:00:00:00");
    if (str_eq(which, "open")) {
        const char *country = uci_get(w, "radio0", "country");
        json_obj_setstr(o, "country", country ? country : "US");
        json_obj_setint(o, "channel", uci_geti(w, "radio0", "channel", 11));
        json_obj_setbool(o, "hidden", uci_sec_get(s, "hidden") && atoi(uci_sec_get(s, "hidden")));
        json_obj_setbool(o, "enabled", !(uci_sec_get(s, "disabled") && atoi(uci_sec_get(s, "disabled"))));
    } else if (str_eq(which, "management")) {
        json_obj_setstr(o, "password", key ? key : "");
        json_obj_setbool(o, "hidden", uci_sec_get(s, "hidden") && atoi(uci_sec_get(s, "hidden")));
        json_obj_setbool(o, "enabled", !(uci_sec_get(s, "disabled") && atoi(uci_sec_get(s, "disabled"))));
    } else if (str_eq(which, "wpa")) {
        json_obj_setstr(o, "auth", enc ? enc : "psk2+ccmp");
        json_obj_setstr(o, "password", key ? key : "");
        json_obj_setstr(o, "confirm_password", key ? key : "");
        json_obj_setbool(o, "hidden", uci_sec_get(s, "hidden") && atoi(uci_sec_get(s, "hidden")));
        json_obj_setbool(o, "enabled", !(uci_sec_get(s, "disabled") && atoi(uci_sec_get(s, "disabled"))));
        json_obj_setbool(o, "capture_handshakes", uci_bool("pineap", "@config[0]", "evil_ap_handshakes", 1));
    }
    uci_free(w);
    char *out = json_dump(o);
    json_free(o);
    return out;
}

int recon_interface_set(const char *iface)
{
    if (!iface || !*iface) return -1;
    uci_put("pineap", "@config[0]", "pineap_interface", iface);
    uci_put("wireless", "radio1", "channel", "1");
    return 0;
}
