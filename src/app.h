/* app.h - mk7d application state and handler prototypes
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef MK7_APP_H
#define MK7_APP_H

#include "common.h"
#include "http.h"
#include "json.h"
#include "uci.h"

#define MK7_ETC      "/etc/pineapple"
#define MK7_STATE    "/etc/pineapple/mk7oss"
#define MK7_RUN      "/var/run"
#define MK7_RECON_DB "/root/recon.db"
#define MK7_HANDSHAKES "/root/handshakes"

typedef struct {
    char server_id[64];
    char secret[128];
    int  token_ttl;
    char ui_dir[PATH_MAX];
    char alt_ui_dir[PATH_MAX];
    char state_dir[PATH_MAX];
    int  port;
    int  mock;            /* no privileged/hardware operations */
    int  verbose;
} app_t;

extern app_t g_app;

/* ---------- auth ---------- */
typedef struct {
    char user[64];
    long long expiry;      /* epoch seconds */
    int  valid;
} auth_ctx;

int  auth_init(void);
int  auth_check(http_req *req, auth_ctx *ctx);
char *auth_login(const char *user, const char *pass);
int  auth_set_password(const char *user, const char *pass, char *err, size_t errlen);
int  auth_verify_password(const char *user, const char *pass);
int  auth_session_count(void);

/* ---------- storage (sqlite) ---------- */
int  store_init(void);
void store_shutdown(void);
/* notifications */
typedef struct {
    int id;
    long long ts;
    int level;
    int displayed;
    int read;
    char module[64];
    char message[512];
} notification;
int  store_notif_add(const char *module, int level, const char *message);
int  store_notif_list(notification *out, int max);
int  store_notif_mark(int id, int what, int val);
int  store_notif_delete(int id);
int  store_notif_clear(void);
/* recon */
typedef struct {
    int scan_id;
    char name[128];
    long long started, stopped;
    int band;
    int continuous;
    int auto_handshake;
    int aps;
    int clients;
} recon_scan;
int  store_scan_add(recon_scan *s);
int  store_scan_update(recon_scan *s);
int  store_scan_delete(int id);
int  store_scan_list(recon_scan *out, int max);
int  store_scan_get(int id, recon_scan *out);
int  store_scan_current(int *id);
int  store_scan_set_current(int id);
/* ssid pool + filters */
int  store_ssid_add(const char *ssid, int user_created);
int  store_ssid_del(const char *ssid);
int  store_ssid_clear(void);
int  store_ssid_list(char ***out, int *n);
int  store_filter_add(const char *kind, const char *value);
int  store_filter_del(const char *kind, const char *value);
int  store_filter_clear(const char *kind);
int  store_filter_list(const char *kind, char ***out, int *n);
/* recon rows */
int store_recon_ap(int scan_id, const char *ssid, const char *bssid,
                   unsigned long long enc, int hidden, int channel, int signal,
                   int wps, int mfp, int probes);
int store_recon_client(int scan_id, const char *mac, const char *bssid,
                       const char *ssid, int broadcast, int direct, int signal);
int store_recon_counts(int scan_id, int *aps, int *clients);
int store_recon_ap_list(int scan_id, const char *search, int page, int page_size,
                        const char *sort_col, const char *sort_dir,
                        jval *aps, int *total);
int store_recon_client_list(int scan_id, const char *search, int page, int page_size,
                            const char *sort_col, const char *sort_dir,
                            jval *clients, int *total);
int store_recon_summary(int scan_id, jval *out);
int store_recon_tag_add(int scan_id, const char *bssid, int tag_number, int tag_length,
                        const void *data, int tag_id);
int store_recon_tags(int scan_id, const char *bssid, jval *arr);
int store_handshake_add(int scan_id, const char *bssid, const char *client, int part_mask, int beacon);
/* previous clients */
int  store_prevclient_add(const char *mac, const char *ssid);
int  store_prevclient_list(char ***macs, char ***ssids, int *n);
int  store_prevclient_del(const char *mac);
/* generic settings key/value */
char *store_setting_get(const char *key, const char *def);
int   store_setting_set(const char *key, const char *value);
int   store_setting_getb(const char *key, int def);
int   store_setting_setb(const char *key, int val);

/* ---------- settings helpers ---------- */
char *sys_hostname(void);
int   sys_set_hostname(const char *name);
long  sys_uptime(void);
int   sys_reboot(void);
int   sys_shutdown(void);
char *sys_cpu_usage(void);
char *sys_mem_usage(void);
int   sys_wireless_apply(void);
char *wifi_iface_status(const char *iface);
char *net_interfaces_json(void);
int   led_set(const char *color, const char *trigger);
char *led_get_all_json(void);
int   wifi_ap_set(const char *which, jval *body, char *err, size_t errlen);
char *wifi_ap_get(const char *which);
int   recon_interface_set(const char *iface);

/* ---------- pineapd client ---------- */
int  pineap_init(void);
int  pineap_running(void);
char *pineap_request(const char *cmd, jval *args); /* returns JSON text */
int  pineap_start(void);
int  pineap_stop(void);
int  pineap_notify_config(void);

/* ---------- recon engine ---------- */
int  recon_init(void);
int  recon_start(jval *settings, char *err, size_t errlen);
int  recon_stop(char *err, size_t errlen);
jval *recon_status(void);
int  recon_running(void);

/* ---------- handlers ---------- */
int h_status(http_req *, http_res *);
int h_device(http_req *, http_res *);
int h_login(http_req *, http_res *);
int h_logout(http_req *, http_res *);
int h_setup_required(http_req *, http_res *);
int h_setup_verified(http_req *, http_res *);
int h_setup_local(http_req *, http_res *);
int h_setup(http_req *, http_res *);
int h_reboot(http_req *, http_res *);
int h_shutdown(http_req *, http_res *);
int h_check_updating(http_req *, http_res *);
int h_dashboard_cards(http_req *, http_res *);
int h_dashboard_news(http_req *, http_res *);
int h_dashboard_ws(http_req *, http_res *);
int h_checkonline(http_req *, http_res *);
int h_lookup_oui(http_req *, http_res *);
int h_logging_system(http_req *, http_res *);
int h_logging_pineap(http_req *, http_res *);
int h_logging_location(http_req *, http_res *);
int h_dinfo(http_req *, http_res *);
int h_klog(http_req *, http_res *);
int h_slog(http_req *, http_res *);
int h_diagnostics_start(http_req *, http_res *);
int h_diagnostics_status(http_req *, http_res *);
int h_firmware_update(http_req *, http_res *);
int h_firmware_upgrading(http_req *, http_res *);
int h_update_apply(http_req *, http_res *);
int h_update_reinstall(http_req *, http_res *);
int h_update_channel(http_req *, http_res *);
int h_update_refresh(http_req *, http_res *);
int h_oui_download(http_req *, http_res *);

int h_settings_leds(http_req *, http_res *);
int h_settings_button(http_req *, http_res *);
int h_settings_timezone(http_req *, http_res *);
int h_settings_synctime(http_req *, http_res *);
int h_settings_resources(http_req *, http_res *);
int h_settings_usb(http_req *, http_res *);
int h_settings_password(http_req *, http_res *);
int h_settings_hostname(http_req *, http_res *);
int h_settings_firewall(http_req *, http_res *);
int h_settings_cloudc2(http_req *, http_res *);
int h_settings_cloudc2_tunneled(http_req *, http_res *);
int h_settings_interfaces(http_req *, http_res *);
int h_settings_routes(http_req *, http_res *);
int h_settings_egress(http_req *, http_res *);
int h_settings_ethernet(http_req *, http_res *);
int h_settings_recon_interface(http_req *, http_res *);
int h_settings_recon_interfaces(http_req *, http_res *);
int h_settings_clientmode_scan(http_req *, http_res *);
int h_settings_clientmode_connect(http_req *, http_res *);
int h_settings_clientmode_disconnect(http_req *, http_res *);
int h_settings_clientmode_status(http_req *, http_res *);
int h_settings_ap(http_req *, http_res *);
int h_settings_ap5(http_req *, http_res *);

int h_pineap_settings(http_req *, http_res *);
int h_pineap_summary(http_req *, http_res *);
int h_pineap_ssids(http_req *, http_res *);
int h_pineap_ssid(http_req *, http_res *);
int h_pineap_filter_list(http_req *, http_res *);
int h_pineap_filter_mode(http_req *, http_res *);
int h_pineap_clients(http_req *, http_res *);
int h_pineap_clients_count(http_req *, http_res *);
int h_pineap_client_kick(http_req *, http_res *);
int h_pineap_previousclients(http_req *, http_res *);
int h_pineap_previousclients_remove(http_req *, http_res *);
int h_pineap_handshakes(http_req *, http_res *);
int h_pineap_handshake_start(http_req *, http_res *);
int h_pineap_handshake_stop(http_req *, http_res *);
int h_pineap_handshake_check(http_req *, http_res *);
int h_pineap_handshake_delete(http_req *, http_res *);
int h_pineap_handshake_location(http_req *, http_res *);
int h_pineap_deauth_ap(http_req *, http_res *);
int h_pineap_deauth_client(http_req *, http_res *);
int h_pineap_enterprise(http_req *, http_res *);
int h_pineap_enterprise_cert(http_req *, http_res *);
int h_pineap_enterprise_data(http_req *, http_res *);
int h_pineap_enterprise_generatecert(http_req *, http_res *);

int h_recon_status(http_req *, http_res *);
int h_recon_start(http_req *, http_res *);
int h_recon_stop(http_req *, http_res *);
int h_recon_scans(http_req *, http_res *);
int h_recon_scan(http_req *, http_res *);
int h_recon_download(http_req *, http_res *);
int h_recon_capabilities(http_req *, http_res *);
int h_recon_tags(http_req *, http_res *);
int h_recon_location(http_req *, http_res *);

int h_module_request(http_req *, http_res *);
void modules_start_all(void);
void modules_stop_all(void);
int h_modules(http_req *, http_res *);
int h_modules_available(http_req *, http_res *);
int h_module_install(http_req *, http_res *);
int h_module_sideload(http_req *, http_res *);
int h_module_favourite(http_req *, http_res *);
int h_module_delete(http_req *, http_res *);
int h_packages(http_req *, http_res *);
int h_packages_install(http_req *, http_res *);
int h_packages_remove(http_req *, http_res *);

int h_notifications(http_req *, http_res *);
int h_notification_item(http_req *, http_res *);
int h_campaigns(http_req *, http_res *);
int h_campaign_item(http_req *, http_res *);
int h_campaign_create(http_req *, http_res *);
int h_campaign_reports(http_req *, http_res *);

/* helpers shared by handlers */
int  require_auth(http_req *req, http_res *res);
int  is_mock(void);
jval *json_ok(void);
jval *json_err_obj(const char *msg);
char *uci_str(const char *conf, const char *sect, const char *opt);
int  uci_bool(const char *conf, const char *sect, const char *opt, int def);
int  uci_num_(const char *conf, const char *sect, const char *opt, int def);
int  uci_put(const char *conf, const char *sect, const char *opt, const char *val);
void uci_commit(const char *conf);
char *run_out(const char *fmt, ...);
int  run_q(const char *fmt, ...);
jval *json_embed(const char *text); /* parse text, fallback to string */
int  b64_field(jval *body, const char *key, char **out, size_t *len);
void notify(const char *module, int level, const char *fmt, ...);

#endif
