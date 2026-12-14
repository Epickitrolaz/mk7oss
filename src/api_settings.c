/* api_settings.c - settings handlers
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "app.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

/* ---------------- LEDs ---------------- */
int h_settings_leds(http_req *req, http_res *res)
{
    if (!strcmp(req->method, "GET")) {
        char *s = led_get_all_json();
        jval *v = json_parse_str(s);
        free(s);
        http_send_json(req, res, 200, v ? v : json_obj());
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    jval *arr = json_get(body, "LEDs");
    if (!arr) arr = body; /* single {id,trigger} or {red:...} */
    if (arr->t == JOBJ && json_get(arr, "id")) {
        const char *id = json_gets(arr, "id", "");
        const char *trig = json_gets(arr, "trigger", "off");
        led_set(id, trig);
    } else if (arr->t == JARR) {
        for (size_t i = 0; i < arr->u.a.n; i++) {
            jval *e = arr->u.a.v[i];
            const char *id = json_gets(e, "id", "");
            const char *trig = json_gets(e, "trigger", "off");
            if (*id) led_set(id, trig);
        }
    } else {
        const char *colors[3] = {"red", "green", "blue"};
        for (int i = 0; i < 3; i++) {
            const char *t = json_gets(body, colors[i], NULL);
            if (t) led_set(colors[i], t);
        }
    }
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

/* ---------------- button ---------------- */
int h_settings_button(http_req *req, http_res *res)
{
    const char *path = rooted("/etc/pineapple/button_script");
    if (!strcmp(req->method, "GET")) {
        size_t len = 0;
        char *data = read_file(path, &len);
        jval *o = json_obj();
        json_obj_setstr(o, "button_script", data ? data : "#!/bin/bash\n\nsync\nreboot\n");
        free(data);
        http_send_json(req, res, 200, o);
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    const char *s = body ? json_gets(body, "button_script", NULL) : NULL;
    if (!s) { json_free(body); http_send_json(req, res, 400, json_err_obj("No script")); return 0; }
    write_file(path, s, strlen(s));
    chmod(path, 0755);
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

/* ---------------- time ---------------- */
int h_settings_timezone(http_req *req, http_res *res)
{
    if (!strcmp(req->method, "GET")) {
        char *tz = uci_str("system", "system", "timezone");
        jval *o = json_obj();
        json_obj_setstr(o, "timezone", (tz && *tz) ? tz : "UTC");
        free(tz);
        http_send_json(req, res, 200, o);
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    const char *tz = body ? json_gets(body, "timezone", "UTC") : "UTC";
    uci_put("system", "system", "timezone", tz);
    if (!is_mock()) {
        char *f = xstrdup(rooted("/etc/TZ"));
        write_file(f, tz, strlen(tz));
        free(f);
        setenv("TZ", tz, 1);
        tzset();
    }
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

/* ---------------- UI preferences ---------------- */
int h_settings_theme(http_req *req, http_res *res)
{
    if (!strcmp(req->method, "GET")) {
        char *t = uci_str("system", "system", "mk7oss_theme");
        const char *theme = (t && str_eq(t, "dark")) ? "dark" : "light";
        jval *o = json_obj();
        json_obj_setstr(o, "theme", theme);
        free(t);
        http_send_json(req, res, 200, o);
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    const char *theme = body ? json_gets(body, "theme", NULL) : NULL;
    if (!theme || (strcmp(theme, "light") && strcmp(theme, "dark"))) {
        json_free(body);
        http_send_json(req, res, 400, json_err_obj("Invalid theme"));
        return 0;
    }
    uci_put("system", "system", "mk7oss_theme", theme);
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_settings_synctime(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    const char *ts = body ? json_gets(body, "timestamp", NULL) : NULL;
    if (!ts) { json_free(body); http_send_json(req, res, 400, json_err_obj("No timestamp")); return 0; }
    if (!is_mock()) {
        if (fork() == 0) {
            char *cmd = xasprintf("date -u -s '%s' >/dev/null 2>&1", ts);
            run_q("%s", cmd);
            free(cmd);
            _exit(0);
        }
    }
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

/* ---------------- resources ---------------- */
static void add_fs(jval *arr, const char *dev, const char *fmt, const char *mount)
{
    struct statvfs st;
    if (statvfs(rooted(mount), &st)) return;
    unsigned long long size = (unsigned long long)st.f_blocks * st.f_frsize;
    unsigned long long used = (unsigned long long)(st.f_blocks - st.f_bfree) * st.f_frsize;
    unsigned long long avail = (unsigned long long)st.f_bavail * st.f_frsize;
    jval *o = json_obj();
    char num[32];
    json_obj_setstr(o, "filesystem", dev);
    json_obj_setstr(o, "format", fmt);
    snprintf(num, sizeof num, "%llu", size); json_obj_setstr(o, "size", num);
    snprintf(num, sizeof num, "%llu", used); json_obj_setstr(o, "used", num);
    snprintf(num, sizeof num, "%llu", avail); json_obj_setstr(o, "available", num);
    snprintf(num, sizeof num, "%d%%", size ? (int)(used * 100 / size) : 0);
    json_obj_setstr(o, "usep", num);
    json_obj_setstr(o, "mount", mount);
    json_arr_add(arr, o);
}

int h_settings_resources(http_req *req, http_res *res)
{
    jval *arr = json_arr();
    add_fs(arr, "/dev/mtdblock5", "squashfs", "/rom");
    add_fs(arr, "/dev/mmcblk0", "ext4", "/overlay");
    if (json_len(arr) == 0) add_fs(arr, "/dev/root", "ext4", "/");
    http_send_json(req, res, 200, arr);
    return 0;
}

/* ---------------- USB ---------------- */
int h_settings_usb(http_req *req, http_res *res)
{
    char *out = NULL;
    if (is_mock()) out = xstrdup("");
    else run_shell("lsusb 2>/dev/null", &out, NULL, 8000);
    jval *o = json_obj();
    json_obj_setstr(o, "devices", out ? out : "");
    free(out);
    http_send_json(req, res, 200, o);
    return 0;
}

/* ---------------- users ---------------- */
int h_settings_password(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    const char *oldp = json_gets(body, "old_password", json_gets(body, "current_password", ""));
    const char *newp = json_gets(body, "new_password", "");
    const char *conf = json_gets(body, "confirm_password", json_gets(body, "new_password_repeat", ""));
    if (!auth_verify_password("root", oldp)) {
        json_free(body);
        http_send_json(req, res, 401, json_err_obj("Current password is incorrect"));
        return 0;
    }
    if (conf && *conf && strcmp(newp, conf)) {
        json_free(body);
        http_send_json(req, res, 400, json_err_obj("Passwords must match."));
        return 0;
    }
    char err[256] = "";
    if (auth_set_password("root", newp, err, sizeof(err))) {
        json_free(body);
        http_send_json(req, res, 400, json_err_obj(err));
        return 0;
    }
    json_free(body);
    notify("Settings", 4, "Changed Root Password");
    http_send_json(req, res, 200, json_ok());
    return 0;
}

/* ---------------- management ---------------- */
int h_settings_hostname(http_req *req, http_res *res)
{
    if (!strcmp(req->method, "GET")) {
        char *h = sys_hostname();
        jval *o = json_obj();
        json_obj_setstr(o, "hostname", h);
        free(h);
        http_send_json(req, res, 200, o);
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    const char *h = body ? json_gets(body, "hostname", NULL) : NULL;
    if (!h || !*h) {
        json_free(body);
        http_send_json(req, res, 400, json_err_obj("Invalid hostname"));
        return 0;
    }
    sys_set_hostname(h);
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

static int fw_flag(const char *name)
{
    char *p = xasprintf("/etc/pineapple/%s", name);
    int v = file_exists(rooted(p));
    free(p);
    return v;
}
static void fw_write(const char *name, int on)
{
    char *p = xasprintf("/etc/pineapple/%s", name);
    if (on) write_file(rooted(p), "", 0);
    else unlink(rooted(p));
    free(p);
}

int h_settings_firewall(http_req *req, http_res *res)
{
    if (!strcmp(req->method, "GET")) {
        jval *o = json_obj();
        json_obj_setbool(o, "allowAll", fw_flag("allow_admin_all"));
        json_obj_setbool(o, "allowOpen", fw_flag("allow_open"));
        json_obj_setbool(o, "allowEvil", fw_flag("allow_evil"));
        json_obj_setbool(o, "allowWan", fw_flag("allow_wan"));
        http_send_json(req, res, 200, o);
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    fw_write("allow_admin_all", json_getb(body, "allowAll", 0));
    fw_write("allow_open", json_getb(body, "allowOpen", 0));
    fw_write("allow_evil", json_getb(body, "allowEvil", 0));
    fw_write("allow_wan", json_getb(body, "allowWan", 0));
    json_free(body);
    if (!is_mock()) run_q("/etc/init.d/firewall restart >/dev/null 2>&1");
    http_send_json(req, res, 200, json_ok());
    return 0;
}

/* ---------------- Cloud C2 ---------------- */
int h_settings_cloudc2(http_req *req, http_res *res)
{
    const char *cfg = rooted("/etc/pineapple/c2config");
    if (!strcmp(req->method, "GET")) {
        jval *o = json_obj();
        json_obj_setbool(o, "enrolled", file_exists(cfg));
        json_obj_setbool(o, "tunneled", store_setting_getb("c2_tunneled", 0));
        http_send_json(req, res, 200, o);
        return 0;
    }
    if (!strcmp(req->method, "DELETE")) {
        unlink(cfg);
        store_setting_setb("c2_tunneled", 0);
        http_send_json(req, res, 200, json_ok());
        return 0;
    }
    const char *data = NULL;
    size_t len = 0;
    char *fn = NULL;
    const char *ct = http_header_get(req, "Content-Type");
    if (ct && strstr(ct, "multipart/form-data")) {
        if (http_multipart_get(req, "c2config", &data, &len, &fn)) {
            http_send_json(req, res, 400, json_err_obj("No config file"));
            return 0;
        }
    } else {
        data = req->body; len = req->body_len;
    }
    if (!len) { free(fn); http_send_json(req, res, 400, json_err_obj("Empty config")); return 0; }
    write_file(cfg, data, len);
    free(fn);
    notify("Settings", 4, "Enrolled in Cloud C2");
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_settings_cloudc2_tunneled(http_req *req, http_res *res)
{
    if (!strcmp(req->method, "GET")) {
        jval *o = json_obj();
        json_obj_setbool(o, "tunneled", store_setting_getb("c2_tunneled", 0));
        http_send_json(req, res, 200, o);
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    store_setting_setb("c2_tunneled", json_getb(body, "tunneled", 0));
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

/* ---------------- networking ---------------- */
static jval *iface_to_json(const char *name)
{
    if (!name || strlen(name) >= IFNAMSIZ) return NULL;
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return NULL;
    struct ifreq ifr;
    jval *o = json_obj();
    json_obj_setstr(o, "name", name);
    json_obj_setint(o, "index", (long long)if_nametoindex(name));
    memset(&ifr, 0, sizeof(ifr));
    memcpy(ifr.ifr_name, name, strlen(name) + 1);
    if (!ioctl(s, SIOCGIFMTU, &ifr)) json_obj_setint(o, "mtu", ifr.ifr_mtu);
    else json_obj_setint(o, "mtu", 1500);
    memset(&ifr, 0, sizeof(ifr));
    memcpy(ifr.ifr_name, name, strlen(name) + 1);
    if (!ioctl(s, SIOCGIFHWADDR, &ifr)) {
        const unsigned char *m = (const unsigned char *)ifr.ifr_hwaddr.sa_data;
        char mac[32];
        snprintf(mac, sizeof mac, "%02x:%02x:%02x:%02x:%02x:%02x",
                 m[0], m[1], m[2], m[3], m[4], m[5]);
        json_obj_setstr(o, "hardwareaddr", mac);
    } else {
        json_obj_setstr(o, "hardwareaddr", "");
    }
    jval *flags = json_arr();
    memset(&ifr, 0, sizeof(ifr));
    memcpy(ifr.ifr_name, name, strlen(name) + 1);
    if (!ioctl(s, SIOCGIFFLAGS, &ifr)) {
        if (ifr.ifr_flags & IFF_UP) json_arr_add(flags, json_str("up"));
        if (ifr.ifr_flags & IFF_BROADCAST) json_arr_add(flags, json_str("broadcast"));
        if (ifr.ifr_flags & IFF_LOOPBACK) json_arr_add(flags, json_str("loopback"));
        if (ifr.ifr_flags & IFF_MULTICAST) json_arr_add(flags, json_str("multicast"));
        if (ifr.ifr_flags & IFF_POINTOPOINT) json_arr_add(flags, json_str("pointtopoint"));
    }
    json_obj_set(o, "flags", flags);
    jval *addrs = json_arr();
    struct ifaddrs *ifa = NULL, *cur = NULL;
    if (!getifaddrs(&ifa)) {
        for (cur = ifa; cur; cur = cur->ifa_next) {
            if (!cur->ifa_addr || strcmp(cur->ifa_name, name)) continue;
            char host[128] = "";
            int fam = cur->ifa_addr->sa_family;
            int prefix = 0;
            if (fam == AF_INET) {
                struct sockaddr_in *sin = (struct sockaddr_in *)cur->ifa_addr;
                inet_ntop(AF_INET, &sin->sin_addr, host, sizeof(host));
                if (cur->ifa_netmask) {
                    uint32_t m = ntohl(((struct sockaddr_in *)cur->ifa_netmask)->sin_addr.s_addr);
                    while (m & 0x80000000u) { prefix++; m <<= 1; }
                }
            } else if (fam == AF_INET6) {
                struct sockaddr_in6 *s6 = (struct sockaddr_in6 *)cur->ifa_addr;
                inet_ntop(AF_INET6, &s6->sin6_addr, host, sizeof(host));
                if (cur->ifa_netmask) {
                    const unsigned char *b = ((struct sockaddr_in6 *)cur->ifa_netmask)->sin6_addr.s6_addr;
                    for (int i = 0; i < 16; i++) {
                        unsigned char x = b[i];
                        while (x) { prefix++; x <<= 1; }
                    }
                }
            } else continue;
            char cidr[160];
            snprintf(cidr, sizeof(cidr), "%s/%d", host, prefix);
            jval *a = json_obj();
            json_obj_setstr(a, "addr", cidr);
            json_arr_add(addrs, a);
        }
        freeifaddrs(ifa);
    }
    json_obj_set(o, "addrs", addrs);
    close(s);
    return o;
}

int h_settings_interfaces(http_req *req, http_res *res)
{
    jval *arr = json_arr();
    DIR *d = opendir(rooted("/sys/class/net"));
    if (d) {
        struct dirent *de;
        int idx[128], n = 0;
        char names[128][64];
        while ((de = readdir(d)) && n < 128) {
            if (de->d_name[0] == '.') continue;
            unsigned i = if_nametoindex(de->d_name);
            if (!i) continue;
            idx[n] = (int)i;
            if (strlen(de->d_name) >= sizeof(names[n])) continue;
            memcpy(names[n], de->d_name, strlen(de->d_name) + 1);
            n++;
        }
        closedir(d);
        for (int i = 0; i < n; i++)
            for (int j = i + 1; j < n; j++)
                if (idx[j] < idx[i]) {
                    int t = idx[i]; idx[i] = idx[j]; idx[j] = t;
                    char tn[64];
                    memcpy(tn, names[i], sizeof(tn));
                    memcpy(names[i], names[j], sizeof(names[i]));
                    memcpy(names[j], tn, sizeof(names[j]));
                }
        for (int i = 0; i < n; i++) {
            jval *o = iface_to_json(names[i]);
            if (o) json_arr_add(arr, o);
        }
    }
    http_send_json(req, res, 200, arr);
    return 0;
}

int h_settings_routes(http_req *req, http_res *res)
{
    char *out = NULL;
    if (is_mock()) out = xstrdup("Kernel IP routing table\nDestination     Gateway         Genmask         Flags Metric Ref    Use Iface\n");
    else run_shell("route -n 2>/dev/null", &out, NULL, 5000);
    jval *o = json_obj();
    json_obj_setstr(o, "routes", out ? out : "");
    free(out);
    http_send_json(req, res, 200, o);
    return 0;
}

int h_settings_egress(http_req *req, http_res *res)
{
    if (!strcmp(req->method, "GET")) {
        jval *o = json_obj();
        json_obj_setbool(o, "enabled", fw_flag("allow_egress"));
        http_send_json(req, res, 200, o);
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    int en = body ? json_getb(body, "enabled", 1) : 1;
    fw_write("allow_egress", en);
    json_free(body);
    if (!is_mock()) {
        run_q("/etc/pineapple/apply-egress.sh >/dev/null 2>&1");
        run_q("/etc/init.d/firewall restart >/dev/null 2>&1");
    }
    http_send_json(req, res, 200, json_ok());
    return 0;
}

static char *iface_ip(const char *ifname)
{
    char *out = NULL;
    char *cmd = xasprintf("ip -4 addr show dev %s 2>/dev/null | awk '/inet /{print $2}' | head -1", ifname);
    run_shell(cmd, &out, NULL, 5000);
    free(cmd);
    char *t = out ? str_trim(out) : NULL;
    return xstrdup(t ? t : "");
}

int h_settings_ethernet(http_req *req, http_res *res)
{
    uci_package *n = uci_load("network");
    uci_section *eth = uci_find(n, "eth");
    const char *ifname = eth ? uci_sec_get(eth, "ifname") : NULL;
    if (!ifname) ifname = "eth1";
    if (!if_nametoindex(ifname)) {
        uci_free(n);
        http_send_json(req, res, 404, json_err_obj("No such interface"));
        return 0;
    }
    if (!strcmp(req->method, "GET")) {
        char *ip = iface_ip(ifname);
        const char *proto = uci_sec_get(eth, "proto");
        jval *o = json_obj();
        json_obj_setstr(o, "interface", ifname);
        json_obj_setstr(o, "ip", ip);
        json_obj_setbool(o, "dhcp", str_eq(proto, "dhcp"));
        json_obj_setstr(o, "staticip", uci_sec_get(eth, "ipaddr") ? uci_sec_get(eth, "ipaddr") : "");
        json_obj_setstr(o, "staticnm", uci_sec_get(eth, "netmask") ? uci_sec_get(eth, "netmask") : "");
        json_obj_setstr(o, "staticgw", uci_sec_get(eth, "gateway") ? uci_sec_get(eth, "gateway") : "");
        json_obj_setstr(o, "staticdns", uci_sec_get(eth, "dns") ? uci_sec_get(eth, "dns") : "");
        free(ip);
        uci_free(n);
        http_send_json(req, res, 200, o);
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { uci_free(n); http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    if (json_getb(body, "dhcp", 0)) {
        uci_sec_set(eth, "proto", "dhcp");
        uci_unset(n, eth->name ? eth->name : "eth", "ipaddr");
        uci_unset(n, eth->name ? eth->name : "eth", "netmask");
        uci_unset(n, eth->name ? eth->name : "eth", "gateway");
    } else {
        uci_sec_set(eth, "proto", "static");
        const char *ip = json_gets(body, "staticip", json_gets(body, "ipaddr", NULL));
        const char *nm = json_gets(body, "staticnm", json_gets(body, "netmask", NULL));
        const char *gw = json_gets(body, "staticgw", json_gets(body, "gateway", NULL));
        const char *dns = json_gets(body, "staticdns", json_gets(body, "dns", NULL));
        if (ip) uci_sec_set(eth, "ipaddr", ip);
        if (nm) uci_sec_set(eth, "netmask", nm);
        if (gw) uci_sec_set(eth, "gateway", gw);
        if (dns) uci_sec_set(eth, "dns", dns);
    }
    n->dirty = 1;
    uci_save(n);
    uci_free(n);
    json_free(body);
    if (!is_mock()) run_q("ubus call network reload >/dev/null 2>&1");
    http_send_json(req, res, 200, json_ok());
    return 0;
}

/* ---------------- recon interface ---------------- */
int h_settings_recon_interfaces(http_req *req, http_res *res)
{
    jval *arr = json_arr();
    jval *a = json_obj();
    char *cur = uci_str("pineap", "@config[0]", "pineap_interface");
    json_obj_setstr(a, "interface", (cur && *cur) ? cur : "wlan1mon");
    json_obj_setint(a, "band", 2);
    json_obj_setstr(a, "name", "Internal");
    json_arr_add(arr, a);
    free(cur);
    for (int i = 0; i < 4; i++) {
        char name[16];
        snprintf(name, sizeof name, "wlan3mon");
        if (i) snprintf(name, sizeof name, "wlan%dmon", 3 + i);
        char ifn[32];
        snprintf(ifn, sizeof ifn, "wlan%d", 3 + i);
        if (!if_nametoindex(ifn)) continue;
        jval *x = json_obj();
        json_obj_setstr(x, "interface", name);
        json_obj_setint(x, "band", 2);
        json_obj_setstr(x, "name", "External USB");
        json_arr_add(arr, x);
    }
    jval *o = json_obj();
    json_obj_set(o, "interfaces", arr);
    http_send_json(req, res, 200, o);
    return 0;
}

int h_settings_recon_interface(http_req *req, http_res *res)
{
    if (!strcmp(req->method, "GET")) {
        char *cur = uci_str("pineap", "@config[0]", "pineap_interface");
        jval *o = json_obj();
        json_obj_setstr(o, "interface", (cur && *cur) ? cur : "wlan1mon");
        free(cur);
        http_send_json(req, res, 200, o);
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    const char *iface = body ? json_gets(body, "interface", NULL) : NULL;
    if (!iface || !*iface) {
        json_free(body);
        http_send_json(req, res, 400, json_err_obj("No interface"));
        return 0;
    }
    recon_interface_set(iface);
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

/* ---------------- client mode ---------------- */
static int parse_iw_scan_text(const char *out, jval *arr, char seen[256][18], int *nseen)
{
    if (!out) return 0;
    char *copy = xstrdup(out);
    char *p = copy;
    jval *cur = NULL;
    while (*p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        char *l = str_trim(p);
        if (str_startswith(l, "BSS ")) {
            char bssid[32] = "";
            sscanf(l + 4, "%31s", bssid);
            char *br = strchr(bssid, '(');
            if (br) *br = 0;
            cur = NULL;
            if (*bssid && *nseen < 256) {
                int dup = 0;
                for (int i = 0; i < *nseen; i++)
                    if (str_eq(seen[i], bssid)) { dup = 1; break; }
                if (!dup) {
                    snprintf(seen[(*nseen)++], 18, "%.17s", bssid);
                    cur = json_obj();
                    json_obj_setstr(cur, "bssid", bssid);
                    json_obj_setstr(cur, "ssid", "");
                    json_obj_setint(cur, "signal", -100);
                    json_obj_setstr(cur, "encryption", "none");
                    json_obj_setstr(cur, "password", "");
                    json_obj_setbool(cur, "hidden", 0);
                    json_obj_setint(cur, "channel", 0);
                    json_arr_add(arr, cur);
                }
            }
        } else if (cur) {
            if (str_startswith(l, "signal:")) {
                json_obj_setint(cur, "signal", atoi(str_trim(l + 7)));
            } else if (str_startswith(l, "SSID:")) {
                const char *ssid = str_trim(l + 5);
                if (ssid[0] && strncmp(ssid, "\\x00", 4) != 0)
                    json_obj_setstr(cur, "ssid", ssid);
            } else if (str_startswith(l, "freq:")) {
                int freq = atoi(str_trim(l + 5));
                int ch = 0;
                if (freq >= 2412 && freq <= 2484) ch = (freq - 2407) / 5;
                else if (freq >= 5000 && freq <= 5900) ch = (freq - 5000) / 5;
                if (ch) json_obj_setint(cur, "channel", ch);
            } else if (str_startswith(l, "DS Parameter set: channel")) {
                char *c = strchr(l, ':');
                if (c) json_obj_setint(cur, "channel", atoi(c + 1));
            } else if (str_startswith(l, "RSN:") || str_startswith(l, "WPA:")) {
                json_obj_setstr(cur, "encryption", "psk2+ccmp");
            } else if (strstr(l, "Authentication suites:")) {
                const char *a = strchr(l, ':');
                if (a) {
                    a++;
                    if (strstr(a, "SAE") && !strstr(a, "PSK"))
                        json_obj_setstr(cur, "encryption", "sae");
                    else if (strstr(a, "OWE"))
                        json_obj_setstr(cur, "encryption", "owe");
                    else if (strstr(a, "802.1X"))
                        json_obj_setstr(cur, "encryption", "8021x");
                    else if (strstr(a, "PSK"))
                        json_obj_setstr(cur, "encryption", "psk2+ccmp");
                }
            } else if (str_startswith(l, "capability:") && strstr(l, "Privacy")) {
                if (str_eq(json_gets(cur, "encryption", "none"), "none"))
                    json_obj_setstr(cur, "encryption", "wep");
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    free(copy);
    return 0;
}

static int phy_band_mask(const char *phy)
{
    if (!phy || !*phy) return 0;
    char *cmd = xasprintf("iw phy %s info 2>/dev/null", phy);
    char *out = NULL;
    run_shell(cmd, &out, NULL, 6000);
    free(cmd);
    int mask = 0;
    if (out) {
        if (strstr(out, "Band 1:")) mask |= 2; /* 2.4 GHz */
        if (strstr(out, "Band 2:")) mask |= 1; /* 5 GHz */
    }
    free(out);
    return mask;
}

static int iface_band_mask(const char *iface)
{
    char *cmd = xasprintf("iw dev %s info 2>/dev/null | awk '/wiphy/{print \"phy\"$2; exit}'", iface);
    char *out = NULL;
    run_shell(cmd, &out, NULL, 4000);
    free(cmd);
    if (!out) return 0;
    char *phy = str_trim(out);
    int mask = phy_band_mask(phy);
    free(out);
    return mask;
}

/* The STA interface may not exist yet (it is created only when the UCI
   section is enabled).  Fall back to mapping the radio path to its phy, then
   to the configured band/hwmode, so scan results are still band-filtered. */
static int radio_band_mask(const char *radio)
{
    if (!radio || !*radio) return 0;
    char *path = uci_get_conf("wireless", radio, "path");
    char *band = uci_get_conf("wireless", radio, "band");
    char *hw = uci_get_conf("wireless", radio, "hwmode");
    int mask = 0;
    if (path && *path) {
        char *cmd = xasprintf("for d in /sys/class/ieee80211/phy*; do "
                             "l=$(readlink \"$d/device\" 2>/dev/null); "
                             "case \"$l\" in *\"%s\"*) basename \"$d\"; break;; esac; "
                             "done", path);
        char *out = NULL;
        run_shell(cmd, &out, NULL, 4000);
        free(cmd);
        if (out) {
            char *phy = str_trim(out);
            if (*phy) mask = phy_band_mask(phy);
            free(out);
        }
    }
    if (!mask) {
        if ((band && strstr(band, "5g")) ||
            (hw && (strstr(hw, "11a") || strstr(hw, "11ac") || strstr(hw, "11ad"))))
            mask = 1;
        else if ((band && strstr(band, "2g")) ||
                 (hw && (strstr(hw, "11g") || strstr(hw, "11b") || strstr(hw, "11n"))))
            mask = 2;
    }
    free(path); free(band); free(hw);
    return mask;
}

static void filter_scan_band(jval *arr, int mask)
{
    if (!arr || arr->t != JARR || mask == 3) return;
    size_t n = 0;
    for (size_t i = 0; i < arr->u.a.n; i++) {
        jval *v = arr->u.a.v[i];
        int ch = (int)json_geti(v, "channel", 0);
        int ok = ch <= 0 ||
                 (ch <= 14 && (mask & 2)) ||
                 (ch > 14 && (mask & 1));
        if (ok) arr->u.a.v[n++] = v;
        else json_free(v);
    }
    arr->u.a.n = n;
}

#define CLIENT_IDLE_SSID "mk7oss-client-idle"

static void sec_unset(uci_section *s, const char *opt)
{
    if (!s) return;
    for (size_t i = 0; i < s->nopt; i++) {
        if (str_eq(s->optk[i], opt)) {
            free(s->optk[i]); free(s->optv[i]);
            memmove(&s->optk[i], &s->optk[i + 1], (s->nopt - i - 1) * sizeof(char *));
            memmove(&s->optv[i], &s->optv[i + 1], (s->nopt - i - 1) * sizeof(char *));
            s->nopt--;
            return;
        }
    }
}

static uci_section *find_client_iface(uci_package *w)
{
    for (uci_section *s = w->sections; s; s = s->next) {
        if (!str_eq(s->type, "wifi-iface")) continue;
        const char *in = uci_sec_get(s, "ifname");
        if (in && str_eq(in, "wlan2")) return s;
    }
    for (uci_section *s = w->sections; s; s = s->next) {
        if (!str_eq(s->type, "wifi-iface")) continue;
        const char *mode = uci_sec_get(s, "mode");
        const char *net = uci_sec_get(s, "network");
        if (mode && str_eq(mode, "sta") && net && str_eq(net, "wcli"))
            return s;
    }
    return NULL;
}

static uci_section *pick_radio(uci_package *w, const char *pref)
{
    if (pref && *pref) {
        uci_section *s = uci_find(w, pref);
        if (s && str_eq(s->type, "wifi-device")) return s;
    }
    uci_section *r2 = uci_find(w, "radio2");
    if (r2 && str_eq(r2->type, "wifi-device")) return r2;
    uci_section *last = NULL;
    for (uci_section *s = w->sections; s; s = s->next)
        if (str_eq(s->type, "wifi-device")) last = s;
    return last;
}

static char *client_radio_name(uci_package *w, uci_section *sec)
{
    const char *dev = sec ? uci_sec_get(sec, "device") : NULL;
    if (dev && *dev) return xstrdup(dev);
    uci_section *r = pick_radio(w, NULL);
    return xstrdup(r && r->name ? r->name : "radio0");
}

/* Make sure the STA section exists and is enabled.  Returns non-zero when the
   UCI file changed (and therefore needs a wifi reload). */
static int client_ensure(int clear_stale, char **radio_out)
{
    uci_package *w = uci_load("wireless");
    uci_section *sec = find_client_iface(w);
    int changed = 0;
    if (!sec) {
        sec = uci_add(w, "wifi-iface", NULL);
        uci_section *r = pick_radio(w, NULL);
        const char *dev = r && r->name ? r->name : "radio0";
        uci_sec_set(sec, "device", dev);
        uci_sec_set(sec, "ifname", "wlan2");
        uci_sec_set(sec, "network", "wcli");
        uci_sec_set(sec, "mode", "sta");
        uci_sec_set(sec, "ssid", CLIENT_IDLE_SSID);
        uci_sec_set(sec, "encryption", "none");
        uci_sec_setb(sec, "disabled", 0);
        changed = 1;
    } else {
        const char *dev = uci_sec_get(sec, "device");
        if (!dev || !*dev) {
            uci_section *r = pick_radio(w, NULL);
            uci_sec_set(sec, "device", r && r->name ? r->name : "radio0");
            changed = 1;
        }
        const char *mode = uci_sec_get(sec, "mode");
        if (!mode || !str_eq(mode, "sta")) {
            uci_sec_set(sec, "mode", "sta");
            changed = 1;
        }
        const char *net = uci_sec_get(sec, "network");
        if (!net || !str_eq(net, "wcli")) {
            uci_sec_set(sec, "network", "wcli");
            changed = 1;
        }
        if (uci_sec_get(sec, "default_disabled")) {
            sec_unset(sec, "default_disabled");
            changed = 1;
        }
        const char *dis = uci_sec_get(sec, "disabled");
        if (dis && (str_eq(dis, "1") || str_ieq(dis, "true") || str_ieq(dis, "yes"))) {
            if (clear_stale) {
                uci_sec_set(sec, "ssid", CLIENT_IDLE_SSID);
                uci_sec_set(sec, "encryption", "none");
                sec_unset(sec, "key");
                sec_unset(sec, "bssid");
            }
            uci_sec_setb(sec, "disabled", 0);
            changed = 1;
        }
        if (clear_stale) {
            const char *ss = uci_sec_get(sec, "ssid");
            if (!ss || !*ss) {
                uci_sec_set(sec, "ssid", CLIENT_IDLE_SSID);
                uci_sec_set(sec, "encryption", "none");
                sec_unset(sec, "key");
                sec_unset(sec, "bssid");
                changed = 1;
            }
        }
    }
    char *radio = client_radio_name(w, sec);
    if (changed) {
        w->dirty = 1;
        uci_save(w);
    }
    uci_free(w);
    *radio_out = radio;
    return changed;
}

static void client_reload(const char *radio)
{
    if (radio && *radio)
        run_q("wifi reload %s >/dev/null 2>&1", radio);
    else
        run_q("wifi reload >/dev/null 2>&1");
}

static int wait_iface(const char *iface, int secs)
{
    for (int i = 0; i < secs; i++) {
        if (if_nametoindex(iface)) return 1;
        sleep(1);
    }
    return 0;
}

static int wpa_conf_matches(const char *ssid, const char *key, const char *bssid)
{
    size_t len = 0;
    char *conf = read_file("/var/run/wpa_supplicant-wlan2.conf", &len);
    if (!conf) return 0;
    char needle[512];
    int ok = 1;
    snprintf(needle, sizeof(needle), "ssid=\"%s\"", ssid ? ssid : "");
    if (!strstr(conf, needle)) ok = 0;
    if (ok && key && *key) {
        snprintf(needle, sizeof(needle), "psk=\"%s\"", key);
        if (!strstr(conf, needle)) ok = 0;
    }
    if (ok && bssid && *bssid) {
        snprintf(needle, sizeof(needle), "bssid=%s", bssid);
        if (!strstr(conf, needle)) ok = 0;
    }
    free(conf);
    return ok;
}

static int wait_wpa_conf(const char *ssid, const char *key, const char *bssid, int secs)
{
    for (int i = 0; i < secs; i++) {
        if (if_nametoindex("wlan2") && wpa_conf_matches(ssid, key, bssid))
            return 1;
        sleep(1);
    }
    return 0;
}

static char *log_since(const char *marker)
{
    char *cmd = xasprintf("logread 2>/dev/null | sed -n '/%s/,$p' 2>/dev/null | "
                          "grep -iE 'wlan2|wpa_supplicant' | tail -n 60", marker);
    char *out = NULL;
    run_shell(cmd, &out, NULL, 5000);
    free(cmd);
    return out;
}

static void connect_failure_reason(const char *logs, const char *ssid,
                                   char *err, size_t errlen)
{
    const char *why = NULL;
    if (logs && (strstr(logs, "pre-shared key may be incorrect") ||
                 strstr(logs, "WRONG_KEY") ||
                 strstr(logs, "4-Way Handshake failed")))
        why = "wrong password or incompatible Wi-Fi security";
    else if (logs && (strstr(logs, "No network with SSID") ||
                      strstr(logs, "SSID not found") ||
                      strstr(logs, "CTRL-EVENT-NETWORK-NOT-FOUND")))
        why = "network not found; it may be out of range";
    else if (logs && (strstr(logs, "Failed to create interface") ||
                      strstr(logs, "IFUP_ERROR")))
        why = "the client radio wlan2 did not start";
    else if (logs && strstr(logs, "reason=15"))
        why = "the access point rejected the password (4-way handshake timeout)";
    else
        why = "association timed out";
    snprintf(err, errlen, "Failed to connect to %s: %s",
             (ssid && *ssid) ? ssid : "network", why);
    if (logs && *logs) log_msg(LOG_WARN, "client connect failed: %s", logs);
}

static int scan_one_interface(const char *iface, jval *arr, char seen[256][18], int *nseen)
{
    if (!if_nametoindex(iface)) {
        int waited = 0;
        while (!if_nametoindex(iface) && waited < 8) { sleep(1); waited++; }
        if (!if_nametoindex(iface)) return 0;
    }
    char *cmd = xasprintf("ip link set dev %s up 2>/dev/null; "
                          "iw dev %s scan 2>/dev/null", iface, iface);
    char *out = NULL;
    run_shell(cmd, &out, NULL, 15000);
    free(cmd);
    int before = json_len(arr);
    parse_iw_scan_text(out, arr, seen, nseen);
    free(out);
    if (json_len(arr) > before) return 1;
    /* An active scan returns EBUSY while wpa_supplicant or the radio is
       already scanning; the cached scan dump still contains valid BSSes.
       Right after a reload the supplicant's first scan may not have finished,
       so poll the dump briefly instead of returning an empty list. */
    for (int attempt = 0; attempt < 8; attempt++) {
        cmd = xasprintf("iw dev %s scan dump 2>/dev/null", iface);
        out = NULL;
        run_shell(cmd, &out, NULL, 5000);
        free(cmd);
        parse_iw_scan_text(out, arr, seen, nseen);
        free(out);
        if (json_len(arr) > before) return 1;
        sleep(1);
    }
    return 0;
}

int h_settings_clientmode_scan(http_req *req, http_res *res)
{
    jval *arr = json_arr();
    char seen[256][18];
    int nseen = 0;
    if (!is_mock()) {
        char *radio = NULL;
        int changed = client_ensure(1, &radio);
        if (changed) {
            client_reload(radio);
            wait_wpa_conf(CLIENT_IDLE_SSID, NULL, NULL, 20);
        } else if (!if_nametoindex("wlan2")) {
            if (!wait_iface("wlan2", 10)) {
                client_reload(radio);
                wait_wpa_conf(CLIENT_IDLE_SSID, NULL, NULL, 20);
            }
        }
        if (!if_nametoindex("wlan2")) {
            free(radio);
            jval *e = json_err_obj("Client wireless interface wlan2 is unavailable");
            http_send_json(req, res, 500, e);
            return 0;
        }
        int mask = iface_band_mask("wlan2");
        if (!mask) mask = radio_band_mask(radio);
        if (!mask) mask = 3;
        scan_one_interface("wlan2", arr, seen, &nseen);
        filter_scan_band(arr, mask);
        free(radio);
    }
    jval *o = json_obj();
    json_obj_set(o, "results", arr);
    http_send_json(req, res, 200, o);
    return 0;
}

static int contains_ci(const char *hay, const char *needle)
{
    if (!hay || !needle || !*needle) return 0;
    size_t nl = strlen(needle);
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < nl && hay[i] &&
               tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i]))
            i++;
        if (i == nl) return 1;
    }
    return 0;
}

static int link_matches(const char *link, const char *bssid, const char *ssid)
{
    if (!link || !strstr(link, "Connected")) return 0;
    if (bssid && *bssid) return contains_ci(link, bssid);
    if (ssid && *ssid) {
        const char *p = strstr(link, "SSID:");
        if (!p) return 0;
        p += 5;
        const char *e = strchr(p, '\n');
        char tmp[256];
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n >= sizeof(tmp)) n = sizeof(tmp) - 1;
        memcpy(tmp, p, n);
        tmp[n] = 0;
        return str_eq(str_trim(tmp), ssid);
    }
    return 1;
}

static int log_connect_state(const char *logs, const char *bssid)
{
    if (!logs) return 0;
    if (strstr(logs, "pre-shared key may be incorrect") ||
        strstr(logs, "WRONG_KEY") ||
        strstr(logs, "4-Way Handshake failed"))
        return -1;
    if (strstr(logs, "CTRL-EVENT-CONNECTED") &&
        (!bssid || !*bssid || contains_ci(logs, bssid)))
        return 1;
    return 0;
}

int h_settings_clientmode_connect(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    const char *ssid = json_gets(body, "ssid", "");
    const char *bssid = json_gets(body, "bssid", "");
    const char *pass = json_gets(body, "password", "");
    const char *enc = json_gets(body, "encryption", "none");
    int hidden = json_getb(body, "hidden", 0);
    int channel = (int)json_geti(body, "channel", 0);
    if (!ssid || !*ssid) {
        json_free(body);
        http_send_json(req, res, 400, json_err_obj("No network selected"));
        return 0;
    }
    if (enc && (strstr(enc, "8021x") || strstr(enc, "wpa2+ccmp") || strstr(enc, "wpa+ccmp"))) {
        json_free(body);
        http_send_json(req, res, 400,
            json_err_obj("Enterprise/802.1X networks are not supported in Client Mode"));
        return 0;
    }

    char *radio = NULL;
    client_ensure(0, &radio);
    if (channel > 0) {
        int mask = iface_band_mask("wlan2");
        if (!mask) mask = radio_band_mask(radio);
        if (mask && !((channel <= 14 && (mask & 2)) ||
                      (channel > 14 && (mask & 1)))) {
            free(radio);
            json_free(body);
            http_send_json(req, res, 400,
                json_err_obj("Selected network is on a band not supported by the client radio"));
            return 0;
        }
    }

    uci_package *w = uci_load("wireless");
    uci_section *sec = find_client_iface(w);
    if (!sec) {
        free(radio);
        uci_free(w);
        json_free(body);
        http_send_json(req, res, 500, json_err_obj("Client interface wlan2 is unavailable"));
        return 0;
    }
    const char *dev = uci_sec_get(sec, "device");
    if (!dev || !*dev) {
        uci_section *r = pick_radio(w, radio);
        uci_sec_set(sec, "device", r && r->name ? r->name : "radio0");
    }
    const char *old_ssid = uci_sec_get(sec, "ssid");
    const char *old_enc = uci_sec_get(sec, "encryption");
    const char *old_key = uci_sec_get(sec, "key");
    const char *old_bssid = uci_sec_get(sec, "bssid");
    const char *want_enc = *enc ? enc : "none";
    const char *want_key = (*pass && !str_eq(want_enc, "none")) ? pass : "";
    int same_cfg = old_ssid && str_eq(old_ssid, ssid) &&
                   str_eq(old_enc ? old_enc : "none", want_enc) &&
                   str_eq(old_key ? old_key : "", want_key) &&
                   ((!old_bssid || !*old_bssid) ? !*bssid
                                                : (*bssid && str_ieq(old_bssid, bssid)));
    int already = 0;
    if (!is_mock() && if_nametoindex("wlan2")) {
        char *link_now = NULL;
        run_shell("iw dev wlan2 link 2>/dev/null", &link_now, NULL, 4000);
        already = link_matches(link_now, bssid, ssid);
        free(link_now);
    }
    uci_sec_set(sec, "ifname", "wlan2");
    uci_sec_set(sec, "network", "wcli");
    uci_sec_set(sec, "mode", "sta");
    uci_sec_set(sec, "ssid", ssid);
    if (*bssid) uci_sec_set(sec, "bssid", bssid);
    else sec_unset(sec, "bssid");
    uci_sec_set(sec, "encryption", *enc ? enc : "none");
    if (*pass && !str_eq(enc, "none")) uci_sec_set(sec, "key", pass);
    else sec_unset(sec, "key");
    uci_sec_setb(sec, "hidden", hidden);
    uci_sec_setb(sec, "disabled", 0);
    sec_unset(sec, "default_disabled");
    w->dirty = 1;
    uci_save(w);
    uci_free(w);

    int connected = is_mock();
    char marker[64] = "";
    char *ip = NULL;
    char warn[192] = "";
    if (!is_mock()) {
        if (same_cfg && already) {
            connected = 1;
        } else {
            /* Rapid disconnect/scan/connect sequences can leave a netifd
               reload in flight.  Try once, and retry a failed association
               once after the radio has settled. */
            for (int attempt = 0; attempt < 2 && !connected; attempt++) {
                if (attempt) sleep(2);
                snprintf(marker, sizeof(marker), "mk7oss-connect-%lld-%d", now_ms(), attempt);
                run_q("logger -t mk7oss '%s' >/dev/null 2>&1", marker);
                client_reload(radio);
                wait_wpa_conf(ssid, want_key, *bssid ? bssid : NULL, 20);
                for (int i = 0; i < 45 && !connected; i++) {
                    sleep(1);
                    char *logs = log_since(marker);
                    int state = log_connect_state(logs, bssid);
                    free(logs);
                    if (state < 0) break;
                    if (state == 1 && if_nametoindex("wlan2")) {
                        char *link = NULL;
                        run_shell("iw dev wlan2 link 2>/dev/null", &link, NULL, 4000);
                        connected = link_matches(link, bssid, ssid);
                        free(link);
                        if (connected) break;
                    }
                }
                if (!connected) log_msg(LOG_WARN, "client connect attempt %d failed", attempt + 1);
            }
        }
        if (connected) {
            int link_lost = 0;
            for (int i = 0; i < 30; i++) {
                ip = iface_ip("wlan2");
                if (ip && *ip) break;
                free(ip);
                ip = NULL;
                char *link = NULL;
                run_shell("iw dev wlan2 link 2>/dev/null", &link, NULL, 4000);
                int matched = link_matches(link, bssid, ssid);
                free(link);
                if (!matched) { link_lost = 1; break; }
                sleep(1);
            }
            if (link_lost) {
                connected = 0;
            } else if (!ip || !*ip) {
                snprintf(warn, sizeof(warn),
                         "Connected to %s, but DHCP did not provide an IP address", ssid);
            }
        }
    }

    if (connected || is_mock()) {
        notify("Settings", 4, "Client Mode Connected");
        jval *o = json_ok();
        if (ip && *ip) json_obj_setstr(o, "ip", ip);
        if (*warn) json_obj_setstr(o, "warning", warn);
        free(radio);
        json_free(body);
        http_send_json(req, res, 200, o);
    } else {
        char err[320];
        char *logs = is_mock() ? NULL : log_since(marker);
        connect_failure_reason(logs, ssid, err, sizeof(err));
        free(logs);
        free(radio);
        json_free(body);
        http_send_json(req, res, 500, json_err_obj(err));
    }
    free(ip);
    return 0;
}

int h_settings_clientmode_disconnect(http_req *req, http_res *res)
{
    uci_package *w = uci_load("wireless");
    uci_section *sec = find_client_iface(w);
    char *radio = NULL;
    if (sec) {
        radio = client_radio_name(w, sec);
        uci_sec_set(sec, "ssid", CLIENT_IDLE_SSID);
        uci_sec_set(sec, "encryption", "none");
        uci_sec_setb(sec, "disabled", 0);
        sec_unset(sec, "key");
        sec_unset(sec, "bssid");
        sec_unset(sec, "default_disabled");
        w->dirty = 1;
        uci_save(w);
    }
    uci_free(w);
    if (!is_mock()) {
        client_reload(radio);
        wait_wpa_conf(CLIENT_IDLE_SSID, NULL, NULL, 15);
    }
    free(radio);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_settings_clientmode_status(http_req *req, http_res *res)
{
    jval *o = json_obj();
    jval *ifs = json_arr();
    json_arr_add(ifs, json_str("wlan2"));
    json_obj_set(o, "interfaces", ifs);
    char *iface = NULL, *ssid = NULL, *ip = NULL;
    if (!is_mock()) {
        char *link = NULL;
        run_shell("iw dev wlan2 link 2>/dev/null", &link, NULL, 6000);
        if (link && strstr(link, "Connected")) {
            iface = xstrdup("wlan2");
            char *p = strstr(link, "SSID:");
            if (p) {
                p += 5;
                char *e = strchr(p, '\n');
                char *raw = e ? xstrndup(p, (size_t)(e - p)) : xstrdup(p);
                ssid = xstrdup(str_trim(raw));
                free(raw);
            }
            ip = iface_ip("wlan2");
        }
        free(link);
    }
    json_obj_setstr(o, "interface", iface ? iface : "");
    json_obj_setbool(o, "connected", iface != NULL);
    json_obj_setstr(o, "ssid", ssid ? ssid : "");
    json_obj_setstr(o, "ip", ip ? ip : "");
    free(iface); free(ssid); free(ip);
    http_send_json(req, res, 200, o);
    return 0;
}

/* ---------------- AP settings dispatch ---------------- */
static int ap_common(http_req *req, http_res *res, const char *which)
{
    if (str_endswith(which, "5")) {
        http_send_json(req, res, 500, json_err_obj("Not valid on this platform"));
        return 0;
    }
    if (!strcmp(req->method, "GET")) {
        char *s = wifi_ap_get(which);
        jval *v = json_parse_str(s);
        free(s);
        http_send_json(req, res, 200, v ? v : json_obj());
        return 0;
    }
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    char err[256] = "";
    if (wifi_ap_set(which, body, err, sizeof(err))) {
        json_free(body);
        http_send_json(req, res, 500, json_err_obj(err));
        return 0;
    }
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_settings_ap(http_req *req, http_res *res)
{
    const char *p = req->path + strlen("/api/settings/networking/ap/");
    return ap_common(req, res, p);
}
