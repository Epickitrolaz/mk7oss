/* main.c - mk7d entry point, route table and multi-call modes
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "app.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <time.h>

app_t g_app;

int pineapd_main(void);
int cli_main(int argc, char **argv);
int sniff_main(const char *iface, int seconds);

static void on_term(int sig)
{
    (void)sig;
    g_http_stop = 1;
}

static int auth_hook(http_req *req)
{
    auth_ctx ctx;
    memset(&ctx, 0, sizeof(ctx));
    return auth_check(req, &ctx);
}

#define R(m, p, h, a) { m, p, h, a }
#define A 1
#define N 0

static http_route routes[] = {
    /* public */
    R("POST", "/api/login", h_login, N),
    R("POST", "/api/logout", h_logout, N),
    R("GET", "/api/setupRequired", h_setup_required, N),
    R("GET", "/api/setupVerified", h_setup_verified, N),
    R("GET", "/api/setupLocal", h_setup_local, N),
    R("POST", "/api/setup", h_setup, N),
    R("GET", "/api/checkUpdating", h_check_updating, N),

    /* system */
    R("GET", "/api/status", h_status, A),
    R("GET", "/api/device", h_device, A),
    R("POST", "/api/reboot", h_reboot, A),
    R("POST", "/api/shutdown", h_shutdown, A),
    R("GET", "/api/dashboard/cards", h_dashboard_cards, A),
    R("GET", "/api/dashboard/news", h_dashboard_news, A),
    R("GET", "/api/dashboard/openWs", h_dashboard_ws, A),
    R("GET", "/api/helpers/checkonline", h_checkonline, A),
    R("GET", "/api/helpers/lookupOUI/{mac}", h_lookup_oui, A),
    R("GET", "/api/logging/system", h_logging_system, A),
    R("GET", "/api/logging/pineap", h_logging_pineap, A),
    R("*", "/api/logging/pineap/location", h_logging_location, A),
    R("GET", "/api/settings/developer/dinfo", h_dinfo, A),
    R("GET", "/api/settings/developer/klog", h_klog, A),
    R("GET", "/api/settings/developer/slog", h_slog, A),
    R("POST", "/api/settings/diagnostics/start", h_diagnostics_start, A),
    R("GET", "/api/settings/diagnostics/status", h_diagnostics_status, A),
    R("PUT", "/api/settings/firmware/update", h_firmware_update, A),
    R("GET", "/api/settings/firmware/upgrading", h_firmware_upgrading, A),
    R("POST", "/api/settings/update/apply", h_update_apply, A),
    R("POST", "/api/settings/update/reinstall", h_update_reinstall, A),
    R("*", "/api/settings/update/channel", h_update_channel, A),
    R("GET", "/api/settings/update/refresh", h_update_refresh, A),
    R("POST", "/api/settings/ui/oui/download", h_oui_download, A),

    /* settings */
    R("*", "/api/settings/leds", h_settings_leds, A),
    R("*", "/api/settings/button", h_settings_button, A),
    R("*", "/api/settings/timezone", h_settings_timezone, A),
    R("PUT", "/api/settings/synctime", h_settings_synctime, A),
    R("GET", "/api/settings/resources", h_settings_resources, A),
    R("GET", "/api/settings/usb", h_settings_usb, A),
    R("PUT", "/api/settings/users/password", h_settings_password, A),
    R("*", "/api/settings/management/hostname", h_settings_hostname, A),
    R("*", "/api/settings/management/firewall", h_settings_firewall, A),
    R("*", "/api/settings/cloudc2/config", h_settings_cloudc2, A),
    R("*", "/api/settings/cloudc2/tunneled", h_settings_cloudc2_tunneled, A),
    R("GET", "/api/settings/networking/interfaces", h_settings_interfaces, A),
    R("GET", "/api/settings/networking/routes", h_settings_routes, A),
    R("*", "/api/settings/networking/egress", h_settings_egress, A),
    R("*", "/api/settings/networking/ethernet", h_settings_ethernet, A),
    R("*", "/api/settings/networking/recon/interface", h_settings_recon_interface, A),
    R("GET", "/api/settings/networking/recon/interfaces", h_settings_recon_interfaces, A),
    R("POST", "/api/settings/networking/clientmode/scan", h_settings_clientmode_scan, A),
    R("POST", "/api/settings/networking/clientmode/connect", h_settings_clientmode_connect, A),
    R("POST", "/api/settings/networking/clientmode/disconnect", h_settings_clientmode_disconnect, A),
    R("GET", "/api/settings/networking/clientmode/status", h_settings_clientmode_status, A),
    R("*", "/api/settings/networking/ap/open", h_settings_ap, A),
    R("*", "/api/settings/networking/ap/open5", h_settings_ap, A),
    R("*", "/api/settings/networking/ap/management", h_settings_ap, A),
    R("*", "/api/settings/networking/ap/management5", h_settings_ap, A),
    R("*", "/api/settings/networking/ap/wpa", h_settings_ap, A),
    R("*", "/api/settings/networking/ap/wpa5", h_settings_ap, A),

    /* pineap */
    R("*", "/api/pineap/settings", h_pineap_settings, A),
    R("GET", "/api/pineap/summary", h_pineap_summary, A),
    R("*", "/api/pineap/ssids", h_pineap_ssids, A),
    R("*", "/api/pineap/ssids/ssid", h_pineap_ssid, A),
    R("*", "/api/pineap/filters/client/list", h_pineap_filter_list, A),
    R("*", "/api/pineap/filters/client/mode", h_pineap_filter_mode, A),
    R("*", "/api/pineap/filters/ssid/list", h_pineap_filter_list, A),
    R("*", "/api/pineap/filters/ssid/mode", h_pineap_filter_mode, A),
    R("GET", "/api/pineap/clients", h_pineap_clients, A),
    R("GET", "/api/pineap/clients/count", h_pineap_clients_count, A),
    R("DELETE", "/api/pineap/clients/kick", h_pineap_client_kick, A),
    R("GET", "/api/pineap/previousclients", h_pineap_previousclients, A),
    R("DELETE", "/api/pineap/previousclients/remove", h_pineap_previousclients_remove, A),
    R("GET", "/api/pineap/handshakes", h_pineap_handshakes, A),
    R("POST", "/api/pineap/handshakes/start", h_pineap_handshake_start, A),
    R("POST", "/api/pineap/handshakes/stop", h_pineap_handshake_stop, A),
    R("GET", "/api/pineap/handshakes/check", h_pineap_handshake_check, A),
    R("*", "/api/pineap/handshakes/delete", h_pineap_handshake_delete, A),
    R("*", "/api/pineap/handshakes/location", h_pineap_handshake_location, A),
    R("POST", "/api/pineap/deauth/ap", h_pineap_deauth_ap, A),
    R("POST", "/api/pineap/deauth/client", h_pineap_deauth_client, A),
    R("*", "/api/pineap/enterprise/settings", h_pineap_enterprise, A),
    R("*", "/api/pineap/enterprise/settings5", h_pineap_enterprise, A),
    R("*", "/api/pineap/enterprise/cert", h_pineap_enterprise_cert, A),
    R("*", "/api/pineap/enterprise/basicdata", h_pineap_enterprise_data, A),
    R("*", "/api/pineap/enterprise/challengedata", h_pineap_enterprise_data, A),
    R("POST", "/api/pineap/enterprise/generatecert", h_pineap_enterprise_generatecert, A),

    /* recon */
    R("GET", "/api/recon/status", h_recon_status, A),
    R("POST", "/api/recon/start", h_recon_start, A),
    R("POST", "/api/recon/stop", h_recon_stop, A),
    R("GET", "/api/recon/scans", h_recon_scans, A),
    R("POST", "/api/recon/scans/{id}/download/json", h_recon_scan, A),
    R("GET", "/api/recon/scans/{id}/{sub}", h_recon_scan, A),
    R("POST", "/api/recon/scans/{id}/{sub}", h_recon_scan, A),
    R("GET", "/api/recon/scans/{id}", h_recon_scan, A),
    R("DELETE", "/api/recon/scans/{id}", h_recon_scan, A),
    R("GET", "/api/recon/capabilities", h_recon_capabilities, A),
    R("POST", "/api/recon/tags", h_recon_tags, A),
    R("*", "/api/recon/location", h_recon_location, A),

    /* modules & misc */
    R("GET", "/api/modules", h_modules, A),
    R("POST", "/api/module/request", h_module_request, A),
    R("GET", "/api/modules/available", h_modules_available, A),
    R("PUT", "/api/modules/install", h_module_install, A),
    R("PUT", "/api/modules/sideload/tar", h_module_sideload, A),
    R("POST", "/api/modules/favourite/{name}", h_module_favourite, A),
    R("DELETE", "/api/modules/{name}", h_module_delete, A),
    R("GET", "/api/modules/packages/available", h_packages, A),
    R("GET", "/api/modules/packages/installed", h_packages, A),
    R("POST", "/api/modules/packages/install", h_packages_install, A),
    R("DELETE", "/api/modules/packages/remove", h_packages_remove, A),
    R("GET", "/api/notifications", h_notifications, A),
    R("PUT", "/api/notifications/read", h_notifications, A),
    R("DELETE", "/api/notifications", h_notifications, A),
    R("PUT", "/api/notifications/{id}/displayed", h_notification_item, A),
    R("*", "/api/notifications/{id}", h_notification_item, A),
    R("GET", "/api/campaigns", h_campaigns, A),
    R("PUT", "/api/campaigns/create", h_campaign_create, A),
    R("GET", "/api/campaigns/reports", h_campaign_reports, A),
    R("DELETE", "/api/campaigns/reports", h_campaign_reports, A),
    R("*", "/api/campaigns/{name}", h_campaign_item, A),
    R("PUT", "/api/campaigns/{name}/enable", h_campaign_item, A),
    R("DELETE", "/api/campaigns/{name}/disable", h_campaign_item, A),
};

static void init_identity(void)
{
    mkdir_p(rooted(MK7_STATE), 0700);
    const char *path = rooted(MK7_STATE "/server.json");
    size_t len = 0;
    char *data = read_file(path, &len);
    jval *v = data ? json_parse_str(data) : NULL;
    free(data);
    if (v) {
        snprintf(g_app.server_id, sizeof(g_app.server_id), "%s",
                 json_gets(v, "server_id", ""));
        snprintf(g_app.secret, sizeof(g_app.secret), "%s",
                 json_gets(v, "secret", ""));
        json_free(v);
    }
    if (!g_app.server_id[0]) {
        char *sid = random_hex(8);
        snprintf(g_app.server_id, sizeof(g_app.server_id), "%s", sid);
        free(sid);
    }
    if (!g_app.secret[0]) {
        char *sec = random_hex(32);
        snprintf(g_app.secret, sizeof(g_app.secret), "%s", sec);
        free(sec);
        jval *o = json_obj();
        json_obj_setstr(o, "server_id", g_app.server_id);
        json_obj_setstr(o, "secret", g_app.secret);
        char *s = json_dump(o);
        json_free(o);
        write_file(path, s, strlen(s));
        free(s);
    }
}

static void usage(const char *argv0)
{
    fprintf(stderr,
        "usage: %s [options]\n"
        "  --port N        listen port (default 1471)\n"
        "  --root DIR      fake root for tests\n"
        "  --ui DIR        web UI directory\n"
        "  --mock          do not touch hardware/privileged paths\n"
        "  --verbose       log every request\n"
        "  --pineapd       run the PineAP engine\n"
        "  --cli ...       run the command line client\n",
        argv0);
}

int main(int argc, char **argv)
{
    const char *mode = NULL;
    const char *base = strrchr(argv[0], '/');
    base = base ? base + 1 : argv[0];
    if (!strcmp(base, "pineapd")) mode = "pineapd";
    if (!strcmp(base, "mk7") || !strcmp(base, "pineapple")) mode = "cli";

    memset(&g_app, 0, sizeof(g_app));
    g_app.token_ttl = 172800;
    g_app.port = MK7_SERVER_PORT;
    snprintf(g_app.ui_dir, sizeof(g_app.ui_dir), "/pineapple/ui");
    snprintf(g_app.alt_ui_dir, sizeof(g_app.alt_ui_dir), "/usr/share/mk7oss/ui");

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--port") && i + 1 < argc) g_app.port = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--root") && i + 1 < argc)
            snprintf(g_root, sizeof(g_root), "%s", argv[++i]);
        else if (!strcmp(argv[i], "--ui") && i + 1 < argc)
            snprintf(g_app.ui_dir, sizeof(g_app.ui_dir), "%s", argv[++i]);
        else if (!strcmp(argv[i], "--mock")) { g_app.mock = 1; g_util_mock = 1; }
        else if (!strcmp(argv[i], "--verbose")) g_app.verbose = 1;
        else if (!strcmp(argv[i], "--pineapd")) mode = "pineapd";
        else if (!strcmp(argv[i], "--cli")) mode = "cli";
        else if (!strcmp(argv[i], "--sniff") && i + 1 < argc) {
            const char *iface = argv[++i];
            int secs = (i + 1 < argc && argv[i+1][0] != '-') ? atoi(argv[++i]) : 10;
            return sniff_main(iface, secs);
        }
        else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) { usage(argv[0]); return 0; }
        else if (!strcmp(argv[i], "--version")) { puts(MK7_VERSION_LONG); return 0; }
    }

    if (mode && !strcmp(mode, "pineapd")) {
        if (g_app.mock) { LOGI("mock pineapd"); return 0; }
        return pineapd_main();
    }
    if (mode && !strcmp(mode, "cli")) return cli_main(argc, argv);

    log_init("mk7d");
    g_http_verbose = g_app.verbose;
    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_term;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; /* no SA_RESTART: accept() must return EINTR */
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    char cwd[PATH_MAX];
    if (!getcwd(cwd, sizeof(cwd)) && !g_app.ui_dir[0])
        snprintf(g_app.ui_dir, sizeof(g_app.ui_dir), "ui");
    if (g_app.ui_dir[0] == '/' && !file_exists(g_app.ui_dir)) {
        /* no stock Angular bundle: serve our own UI at / as well */
        snprintf(g_app.ui_dir, sizeof(g_app.ui_dir), "%s", g_app.alt_ui_dir);
    }
    if (!dir_exists(g_app.ui_dir)) {
        if (dir_exists("ui")) snprintf(g_app.ui_dir, sizeof(g_app.ui_dir), "ui");
        else if (dir_exists("../ui")) snprintf(g_app.ui_dir, sizeof(g_app.ui_dir), "../ui");
    }
    if (!dir_exists(g_app.alt_ui_dir)) snprintf(g_app.alt_ui_dir, sizeof(g_app.alt_ui_dir), "%s", g_app.ui_dir);

    init_identity();
    auth_init();
    if (store_init()) { LOGE("cannot open databases"); return 1; }
    if (g_app.mock) {
        mkdir_p(rooted("/var/run"), 0755);
        mkdir_p(rooted("/var/log"), 0755);
        mkdir_p(rooted("/etc/config"), 0755);
        mkdir_p(rooted("/var/run/hostapd"), 0755);
    }
    mkdir_p(rooted("/tmp/modules"), 0755);
    recon_init();
    pineap_init();
    if (!g_app.mock) modules_start_all();

    http_server srv;
    memset(&srv, 0, sizeof(srv));
    srv.port = g_app.port;
    srv.routes = routes;
    srv.nroutes = (int)(sizeof(routes) / sizeof(routes[0]));
    srv.ui_dir = g_app.ui_dir;
    srv.ui_alt_dir = g_app.alt_ui_dir;
    srv.ui_alt_prefix = "/mk7oss/";
    srv.auth_hook = auth_hook;
    LOGI("mk7oss %s starting on 0.0.0.0:%d (ui=%s%s)", MK7_VERSION_LONG,
         g_app.port, g_app.ui_dir, g_app.mock ? ", mock" : "");
    int rc = http_server_run(&srv);
    if (!g_app.mock) modules_stop_all();
    store_shutdown();
    return rc ? 1 : 0;
}
