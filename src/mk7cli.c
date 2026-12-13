/* mk7cli.c - command line client for mk7d
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "app.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

static char g_token[4096];
static int g_json;

static int http_call(const char *method, const char *path, const char *body,
                     char **out, int *status)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(1471);
    inet_pton(AF_INET, "127.0.0.1", &sa.sin_addr);
    if (connect(fd, (struct sockaddr *)&sa, sizeof(sa))) { close(fd); return -1; }
    buf_t req; buf_init(&req);
    buf_printf(&req, "%s %s HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n", method, path);
    if (g_token[0]) buf_printf(&req, "Authorization: Bearer %s\r\n", g_token);
    if (body) {
        buf_printf(&req, "Content-Type: application/json\r\nContent-Length: %zu\r\n", strlen(body));
    }
    buf_adds(&req, "\r\n");
    if (body) buf_adds(&req, body);
    if (write(fd, req.data, req.len) < 0) { buf_free(&req); close(fd); return -1; }
    buf_free(&req);
    buf_t resp; buf_init(&resp);
    char chunk[8192];
    ssize_t n;
    while ((n = read(fd, chunk, sizeof(chunk))) > 0) buf_add(&resp, chunk, (size_t)n);
    close(fd);
    char *sep = strstr(resp.data ? resp.data : "", "\r\n\r\n");
    if (status) *status = 0;
    if (sep && status) sscanf(resp.data, "HTTP/1.1 %d", status);
    char *payload = sep ? xstrdup(sep + 4) : xstrdup("");
    buf_free(&resp);
    *out = payload;
    return 0;
}

static int login(void)
{
    const char *user = getenv("MK7_USER");
    const char *pass = getenv("MK7_PASSWORD");
    if (!user) user = "root";
    if (!pass) pass = "hak5pineapple";
    jval *o = json_obj();
    json_obj_setstr(o, "username", user);
    json_obj_setstr(o, "password", pass);
    char *body = json_dump(o);
    json_free(o);
    char *resp = NULL;
    int st = 0;
    if (http_call("POST", "/api/login", body, &resp, &st) || st != 200) {
        free(body); free(resp);
        fprintf(stderr, "login failed\n");
        return -1;
    }
    free(body);
    jval *v = json_parse_str(resp);
    free(resp);
    const char *tok = v ? json_gets(v, "token", "") : "";
    snprintf(g_token, sizeof(g_token), "%s", tok);
    json_free(v);
    return g_token[0] ? 0 : -1;
}

static void print_json_or(const char *resp)
{
    if (g_json) { printf("%s\n", resp); return; }
}

static int cmd_status(void)
{
    char *resp = NULL; int st = 0;
    if (http_call("GET", "/api/status", NULL, &resp, &st) || st != 200) {
        fprintf(stderr, "device unreachable\n"); free(resp); return 1;
    }
    if (g_json) { print_json_or(resp); free(resp); return 0; }
    jval *v = json_parse_str(resp);
    printf("WiFi Pineapple Mark VII\n");
    printf("  firmware : %s\n", json_gets(v, "versionString", "?"));
    printf("  uptime   : %lld s\n", json_geti(v, "uptime", 0));
    printf("  hostname : %s\n", json_gets(v, "hostname", "?"));
    json_free(v);
    free(resp);
    return 0;
}

static int cmd_pineap(const char *action)
{
    char *resp = NULL; int st = 0;
    char body[512];
    if (!action) {
        if (http_call("GET", "/api/pineap/summary", NULL, &resp, &st)) return 1;
        if (g_json) { print_json_or(resp); free(resp); return 0; }
        jval *v = json_parse_str(resp);
        printf("PineAP: karma=%s open=%s wpa=%s enterprise=%s clients-filter=%s ssid-filter=%s\n",
               json_gets(v, "karmaNetwork", "?"),
               json_getb(v, "openVisible", 0) ? "on" : "off",
               json_getb(v, "wpaEnabled", 0) ? "on" : "off",
               json_getb(v, "enterpriseEnabled", 0) ? "on" : "off",
               json_gets(v, "clientFilterMode", "?"),
               json_gets(v, "ssidFilterMode", "?"));
        json_free(v);
        free(resp);
        return 0;
    }
    snprintf(body, sizeof(body), "{\"mode\":\"advanced\",\"settings\":{\"enablePineAP\":%s}}",
             !strcmp(action, "on") ? "true" : "false");
    if (http_call("PUT", "/api/pineap/settings", body, &resp, &st)) return 1;
    printf("%s\n", resp);
    free(resp);
    return st == 200 ? 0 : 1;
}

static int cmd_ssid(int argc, char **argv)
{
    char *resp = NULL; int st = 0;
    if (argc < 1 || !strcmp(argv[0], "list")) {
        if (http_call("GET", "/api/pineap/ssids", NULL, &resp, &st)) return 1;
        if (g_json) { print_json_or(resp); free(resp); return 0; }
        jval *v = json_parse_str(resp);
        const char *ssids = json_gets(v, "ssids", "");
        char **lines = NULL; int n = str_split(ssids, '\n', &lines, 0);
        for (int i = 0; i < n; i++) if (*lines[i]) printf("%s\n", lines[i]);
        str_freev(lines, n);
        json_free(v);
        free(resp);
        return 0;
    }
    if (argc < 2) { fprintf(stderr, "usage: ssid add|del NAME\n"); return 2; }
    char *b64 = b64_encode((const unsigned char *)argv[1], strlen(argv[1]));
    char *body = xasprintf("{\"ssid\":\"%s\"}", b64);
    const char *method = !strcmp(argv[0], "del") ? "DELETE" : "PUT";
    if (http_call(method, "/api/pineap/ssids/ssid", body, &resp, &st)) return 1;
    printf("%s\n", resp);
    free(body); free(b64); free(resp);
    return st == 200 ? 0 : 1;
}

static int cmd_recon(int argc, char **argv)
{
    char *resp = NULL; int st = 0;
    if (argc == 0 || !strcmp(argv[0], "status")) {
        if (http_call("GET", "/api/recon/status", NULL, &resp, &st)) return 1;
        if (g_json) { print_json_or(resp); free(resp); return 0; }
        jval *v = json_parse_str(resp);
        printf("scan: %s  progress: %lld%%  scanID: %lld\n",
               json_getb(v, "scanRunning", 0) ? "running" : "idle",
               json_geti(v, "scanPercent", 0), json_geti(v, "scanID", 0));
        json_free(v); free(resp);
        return 0;
    }
    if (!strcmp(argv[0], "start")) {
        int dur = argc > 1 ? atoi(argv[1]) : 30;
        char body[256];
        snprintf(body, sizeof(body),
                 "{\"live\":false,\"autoHandshake\":false,\"scan_time\":%d,\"band\":\"0\"}", dur);
        if (http_call("POST", "/api/recon/start", body, &resp, &st)) return 1;
        printf("%s\n", resp); free(resp);
        return st == 200 ? 0 : 1;
    }
    if (!strcmp(argv[0], "stop")) {
        if (http_call("POST", "/api/recon/stop", "{}", &resp, &st)) return 1;
        printf("%s\n", resp); free(resp);
        return st == 200 ? 0 : 1;
    }
    if (!strcmp(argv[0], "scans")) {
        if (http_call("GET", "/api/recon/scans", NULL, &resp, &st)) return 1;
        if (g_json) { print_json_or(resp); free(resp); return 0; }
        jval *v = json_parse_str(resp);
        for (size_t i = 0; v && i < json_len(v); i++) {
            jval *e = json_get(v, "0");
            (void)e;
            jval *item = v->t == JARR ? v->u.a.v[i] : NULL;
            if (item) printf("%lld  %s\n", json_geti(item, "scan_id", -1),
                             json_gets(item, "date", ""));
        }
        json_free(v); free(resp);
        return 0;
    }
    fprintf(stderr, "usage: recon start [seconds] | stop | status | scans\n");
    return 2;
}

static int cmd_clients(void)
{
    char *resp = NULL; int st = 0;
    if (http_call("GET", "/api/pineap/clients", NULL, &resp, &st)) return 1;
    if (g_json) { print_json_or(resp); free(resp); return 0; }
    jval *v = json_parse_str(resp);
    if (v && v->t == JARR) {
        for (size_t i = 0; i < json_len(v); i++) {
            jval *e = v->u.a.v[i];
            printf("%-18s %-32s %s\n", json_gets(e, "client_mac", "?"),
                   json_gets(e, "client_ssid", ""),
                   json_getb(e, "associated", 0) ? "associated" : "probe");
        }
    }
    json_free(v); free(resp);
    return 0;
}

static int cmd_reboot(void)
{
    char *resp = NULL; int st = 0;
    if (http_call("POST", "/api/reboot", "{}", &resp, &st)) return 1;
    printf("%s\n", resp); free(resp);
    return 0;
}

static void usage(void)
{
    puts("usage: mk7 [-j|--json] <command>\n"
         "  status                 device status\n"
         "  clients                PineAP client list\n"
         "  pineap [on|off]        PineAP summary or toggle\n"
         "  ssid list|add|del ...  manage the SSID pool\n"
         "  recon start [secs]|stop|status|scans\n"
         "  reboot                 reboot the device\n"
         "  version                print version");
}

int cli_main(int argc, char **argv)
{
    const char *cmd = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-j") || !strcmp(argv[i], "--json")) g_json = 1;
        else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) { usage(); return 0; }
        else if (!strcmp(argv[i], "--version")) { puts(MK7_VERSION_LONG); return 0; }
        else if (!cmd) cmd = argv[i];
        else break;
    }
    if (!cmd) { usage(); return 2; }
    int rest_idx = 0;
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], cmd)) { rest_idx = i + 1; break; }
    int restc = argc - rest_idx;
    char **rest = argv + rest_idx;
    if (!strcmp(cmd, "version")) { puts(MK7_VERSION_LONG); return 0; }
    if (login()) return 1;
    if (!strcmp(cmd, "status")) return cmd_status();
    if (!strcmp(cmd, "clients")) return cmd_clients();
    if (!strcmp(cmd, "pineap")) return cmd_pineap(restc ? rest[0] : NULL);
    if (!strcmp(cmd, "ssid")) return cmd_ssid(restc, rest);
    if (!strcmp(cmd, "recon")) return cmd_recon(restc, rest);
    if (!strcmp(cmd, "reboot")) return cmd_reboot();
    fprintf(stderr, "unknown command: %s\n", cmd);
    usage();
    return 2;
}
