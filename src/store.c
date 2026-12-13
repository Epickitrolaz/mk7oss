/* store.c - sqlite-backed persistent state
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "app.h"

#include <pthread.h>
#include <sqlite3.h>

#define STATE_DB "/etc/pineapple/mk7oss/store.db"

static sqlite3 *g_state;
static sqlite3 *g_recon;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static int exec_sql(sqlite3 *db, const char *sql)
{
    char *err = NULL;
    if (sqlite3_exec(db, sql, NULL, NULL, &err) != SQLITE_OK) {
        LOGE("sqlite: %s (%s)", err ? err : "?", sql);
        sqlite3_free(err);
        return -1;
    }
    return 0;
}

static int open_db(const char *path, sqlite3 **out)
{
    mkdir_p(rooted(MK7_STATE), 0700);
    if (sqlite3_open(rooted(path), out) != SQLITE_OK) {
        LOGE("cannot open %s: %s", path, sqlite3_errmsg(*out));
        return -1;
    }
    sqlite3_busy_timeout(*out, 4000);
    return 0;
}

static int db_healthy(sqlite3 *db, const char *probe)
{
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db, probe, -1, &st, NULL) != SQLITE_OK) return 0;
    int ok = sqlite3_step(st) == SQLITE_ROW;
    sqlite3_finalize(st);
    return ok;
}

static void quarantine(sqlite3 **db, const char *path)
{
    if (*db) { sqlite3_close(*db); *db = NULL; }
    char *old = xasprintf("%s.corrupt-%lld", rooted(path), (long long)now_sec());
    rename(rooted(path), old);
    free(old);
    open_db(path, db);
}

int store_init(void)
{
    if (open_db(STATE_DB, &g_state)) return -1;
    if (open_db(MK7_RECON_DB, &g_recon)) return -1;
    const char *state_schema =
        "CREATE TABLE IF NOT EXISTS notifications ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT, ts INTEGER NOT NULL,"
        " level INTEGER NOT NULL DEFAULT 4, displayed INTEGER NOT NULL DEFAULT 0,"
        " read INTEGER NOT NULL DEFAULT 0, module TEXT NOT NULL DEFAULT '',"
        " message TEXT NOT NULL DEFAULT '');"
        "CREATE TABLE IF NOT EXISTS ssids (ssid TEXT UNIQUE NOT NULL,"
        " user_created INTEGER NOT NULL DEFAULT 0, created_at INTEGER, updated_at INTEGER);"
        "CREATE TABLE IF NOT EXISTS ssid_filter (value TEXT UNIQUE NOT NULL);"
        "CREATE TABLE IF NOT EXISTS mac_filter (value TEXT UNIQUE NOT NULL);"
        "CREATE TABLE IF NOT EXISTS prev_clients (mac TEXT PRIMARY KEY, ssid TEXT, last_seen INTEGER);"
        "CREATE TABLE IF NOT EXISTS settings (key TEXT PRIMARY KEY, value TEXT);"
        "CREATE TABLE IF NOT EXISTS campaigns (name TEXT PRIMARY KEY, enabled INTEGER DEFAULT 0,"
        " created_at INTEGER, config TEXT);";
    const char *recon_schema =
        "CREATE TABLE IF NOT EXISTS scans (scan_id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " name TEXT, started INTEGER, stopped INTEGER, band INTEGER DEFAULT 0,"
        " continuous INTEGER DEFAULT 0, auto_handshake INTEGER DEFAULT 0,"
        " aps INTEGER DEFAULT 0, clients INTEGER DEFAULT 0);"
        "CREATE TABLE IF NOT EXISTS current_scan (id INTEGER PRIMARY KEY CHECK (id = 1), scan_id INTEGER);"
        "CREATE TABLE IF NOT EXISTS aps (scan_id INT, ssid TEXT, bssid TEXT, encryption INT,"
        " hidden INT, channel INT, signal INT, wps INT, first_seen INT NOT NULL, last_seen INT NOT NULL,"
        " probes INT, mfp INT, record_hash INT, PRIMARY KEY(scan_id, bssid));"
        "CREATE TABLE IF NOT EXISTS clients (scan_id INT, mac TEXT, bssid TEXT, first_seen INT NOT NULL,"
        " last_seen INT NOT NULL, broadcast_probes INT, direct_probes INT, record_hash INT,"
        " PRIMARY KEY(scan_id, mac));"
        "CREATE TABLE IF NOT EXISTS handshakes (scan_id INT NOT NULL, bssid TEXT NOT NULL,"
        " client TEXT NOT NULL, part_mask INT NOT NULL, beacon INT NOT NULL,"
        " PRIMARY KEY(scan_id, bssid, part_mask));"
        "CREATE TABLE IF NOT EXISTS tagged_parameters (scan_id INT NOT NULL, bssid TEXT NOT NULL,"
        " tag_number INT NOT NULL, tag_length INT NOT NULL, tag_data BLOB, tag_id INT NOT NULL,"
        " tag_hash INT NOT NULL, updated_at INT NOT NULL, update_count INT NOT NULL,"
        " PRIMARY KEY(scan_id, bssid, tag_id));";
    if (exec_sql(g_state, state_schema)) return -1;
    if (exec_sql(g_recon, recon_schema) || !db_healthy(g_recon, "SELECT count(*) FROM scans")) {
        LOGW("recon database is damaged, rebuilding it");
        quarantine(&g_recon, MK7_RECON_DB);
        if (!g_recon || exec_sql(g_recon, recon_schema)) return -1;
    }
    if (!db_healthy(g_state, "SELECT count(*) FROM notifications")) {
        LOGW("state database is damaged, rebuilding it");
        quarantine(&g_state, STATE_DB);
        if (!g_state || exec_sql(g_state, state_schema)) return -1;
    }
    /* seed SSID pool from the stock database if ours is empty */
    sqlite3_stmt *st = NULL;
    int have = 0;
    if (sqlite3_prepare_v2(g_state, "SELECT count(*) FROM ssids", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) have = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    if (!have) {
        sqlite3 *stock = NULL;
        if (sqlite3_open_v2(rooted("/etc/pineapple/pineapple.db"), &stock,
                            SQLITE_OPEN_READONLY, NULL) == SQLITE_OK) {
            if (sqlite3_prepare_v2(stock, "SELECT ssid FROM ssids", -1, &st, NULL) == SQLITE_OK) {
                while (sqlite3_step(st) == SQLITE_ROW)
                    store_ssid_add((const char *)sqlite3_column_text(st, 0), 0);
                sqlite3_finalize(st);
            }
            sqlite3_close(stock);
        }
    }
    return 0;
}

void store_shutdown(void)
{
    pthread_mutex_lock(&g_lock);
    if (g_state) { sqlite3_close(g_state); g_state = NULL; }
    if (g_recon) { sqlite3_close(g_recon); g_recon = NULL; }
    pthread_mutex_unlock(&g_lock);
}

/* ---------------- notifications ---------------- */
int store_notif_add(const char *module, int level, const char *message)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    if (sqlite3_prepare_v2(g_state,
        "INSERT INTO notifications(ts,level,displayed,read,module,message) VALUES(?,?,0,0,?,?)",
        -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(st, 1, now_sec());
        sqlite3_bind_int(st, 2, level);
        sqlite3_bind_text(st, 3, module ? module : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 4, message ? message : "", -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_DONE) rc = (int)sqlite3_last_insert_rowid(g_state);
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int store_notif_list(notification *out, int max)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int n = 0;
    if (sqlite3_prepare_v2(g_state,
        "SELECT id,ts,level,displayed,read,module,message FROM notifications ORDER BY id DESC LIMIT ?",
        -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, max > 0 ? max : 100);
        while (sqlite3_step(st) == SQLITE_ROW && n < max) {
            notification *x = &out[n++];
            memset(x, 0, sizeof(*x));
            x->id = sqlite3_column_int(st, 0);
            x->ts = sqlite3_column_int64(st, 1);
            x->level = sqlite3_column_int(st, 2);
            x->displayed = sqlite3_column_int(st, 3);
            x->read = sqlite3_column_int(st, 4);
            snprintf(x->module, sizeof(x->module), "%s", (const char *)sqlite3_column_text(st, 5));
            snprintf(x->message, sizeof(x->message), "%s", (const char *)sqlite3_column_text(st, 6));
        }
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return n;
}

int store_notif_mark(int id, int what, int val)
{
    const char *col = what == 1 ? "displayed" : "read";
    char sql[128];
    snprintf(sql, sizeof sql, "UPDATE notifications SET %s=? WHERE id=?", col);
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    if (sqlite3_prepare_v2(g_state, sql, -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, val);
        sqlite3_bind_int(st, 2, id);
        rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int store_notif_delete(int id)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    const char *sql = id > 0 ? "DELETE FROM notifications WHERE id=?" : "DELETE FROM notifications";
    if (sqlite3_prepare_v2(g_state, sql, -1, &st, NULL) == SQLITE_OK) {
        if (id > 0) sqlite3_bind_int(st, 1, id);
        rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int store_notif_clear(void) { return store_notif_delete(0); }

/* ---------------- scans ---------------- */
int store_scan_add(recon_scan *s)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int id = 0;
    if (sqlite3_prepare_v2(g_recon, "SELECT COALESCE(MAX(scan_id)+1,0) FROM scans", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    if (sqlite3_prepare_v2(g_recon,
        "INSERT INTO scans(scan_id,name,started,stopped,band,continuous,auto_handshake,aps,clients)"
        " VALUES(?,?,?,0,?,?,?,0,0)", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, id);
        sqlite3_bind_text(st, 2, s->name, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(st, 3, s->started);
        sqlite3_bind_int(st, 4, s->band);
        sqlite3_bind_int(st, 5, s->continuous);
        sqlite3_bind_int(st, 6, s->auto_handshake);
        if (sqlite3_step(st) != SQLITE_DONE) id = -1;
        sqlite3_finalize(st);
    } else id = -1;
    pthread_mutex_unlock(&g_lock);
    return id;
}

int store_scan_update(recon_scan *s)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    if (sqlite3_prepare_v2(g_recon,
        "UPDATE scans SET stopped=?,aps=?,clients=? WHERE scan_id=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(st, 1, s->stopped);
        sqlite3_bind_int(st, 2, s->aps);
        sqlite3_bind_int(st, 3, s->clients);
        sqlite3_bind_int(st, 4, s->scan_id);
        rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int store_scan_delete(int id)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    const char *sqls[] = {
        "DELETE FROM scans WHERE scan_id=?",
        "DELETE FROM aps WHERE scan_id=?",
        "DELETE FROM clients WHERE scan_id=?",
        "DELETE FROM handshakes WHERE scan_id=?",
        "DELETE FROM tagged_parameters WHERE scan_id=?"
    };
    for (int i = 0; i < 5; i++) {
        if (sqlite3_prepare_v2(g_recon, sqls[i], -1, &st, NULL) == SQLITE_OK) {
            sqlite3_bind_int(st, 1, id);
            sqlite3_step(st);
            sqlite3_finalize(st);
        }
    }
    pthread_mutex_unlock(&g_lock);
    return 0;
}

int store_scan_list(recon_scan *out, int max)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int n = 0;
    if (sqlite3_prepare_v2(g_recon,
        "SELECT scan_id,name,started,stopped,band,continuous,auto_handshake,aps,clients"
        " FROM scans ORDER BY scan_id DESC LIMIT ?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, max > 0 ? max : 100);
        while (sqlite3_step(st) == SQLITE_ROW && n < max) {
            recon_scan *x = &out[n++];
            memset(x, 0, sizeof(*x));
            x->scan_id = sqlite3_column_int(st, 0);
            snprintf(x->name, sizeof(x->name), "%s", (const char *)sqlite3_column_text(st, 1));
            x->started = sqlite3_column_int64(st, 2);
            x->stopped = sqlite3_column_int64(st, 3);
            x->band = sqlite3_column_int(st, 4);
            x->continuous = sqlite3_column_int(st, 5);
            x->auto_handshake = sqlite3_column_int(st, 6);
            x->aps = sqlite3_column_int(st, 7);
            x->clients = sqlite3_column_int(st, 8);
        }
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return n;
}

int store_scan_get(int id, recon_scan *out)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    if (sqlite3_prepare_v2(g_recon,
        "SELECT scan_id,name,started,stopped,band,continuous,auto_handshake,aps,clients"
        " FROM scans WHERE scan_id=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, id);
        if (sqlite3_step(st) == SQLITE_ROW) {
            memset(out, 0, sizeof(*out));
            out->scan_id = sqlite3_column_int(st, 0);
            snprintf(out->name, sizeof(out->name), "%s", (const char *)sqlite3_column_text(st, 1));
            out->started = sqlite3_column_int64(st, 2);
            out->stopped = sqlite3_column_int64(st, 3);
            out->band = sqlite3_column_int(st, 4);
            out->continuous = sqlite3_column_int(st, 5);
            out->auto_handshake = sqlite3_column_int(st, 6);
            out->aps = sqlite3_column_int(st, 7);
            out->clients = sqlite3_column_int(st, 8);
            rc = 0;
        }
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int store_scan_current(int *id)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    *id = 0;
    if (sqlite3_prepare_v2(g_recon, "SELECT scan_id FROM current_scan WHERE id=1", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) { *id = sqlite3_column_int(st, 0); rc = 0; }
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int store_scan_set_current(int id)
{
    pthread_mutex_lock(&g_lock);
    int rc = exec_sql(g_recon, "DELETE FROM current_scan");
    if (!rc) {
        sqlite3_stmt *st = NULL;
        if (sqlite3_prepare_v2(g_recon, "INSERT INTO current_scan(id,scan_id) VALUES(1,?)", -1, &st, NULL) == SQLITE_OK) {
            sqlite3_bind_int(st, 1, id);
            rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
            sqlite3_finalize(st);
        }
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

/* ---------------- ssids ---------------- */
int store_ssid_add(const char *ssid, int user_created)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    if (sqlite3_prepare_v2(g_state,
        "INSERT OR IGNORE INTO ssids(ssid,user_created,created_at,updated_at) VALUES(?,?,?,?)",
        -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, ssid, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(st, 2, user_created);
        sqlite3_bind_int64(st, 3, now_sec());
        sqlite3_bind_int64(st, 4, now_sec());
        rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int store_ssid_del(const char *ssid)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    if (sqlite3_prepare_v2(g_state, "DELETE FROM ssids WHERE ssid=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, ssid, -1, SQLITE_TRANSIENT);
        rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int store_ssid_clear(void)
{
    pthread_mutex_lock(&g_lock);
    int rc = exec_sql(g_state, "DELETE FROM ssids");
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int store_ssid_list(char ***out, int *n)
{
    *out = NULL; *n = 0;
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int cap = 32, cnt = 0;
    char **v = xmalloc(sizeof(char *) * (size_t)cap);
    if (sqlite3_prepare_v2(g_state, "SELECT ssid FROM ssids ORDER BY created_at", -1, &st, NULL) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            if (cnt == cap) { cap *= 2; v = xrealloc(v, sizeof(char *) * (size_t)cap); }
            v[cnt++] = xstrdup((const char *)sqlite3_column_text(st, 0));
        }
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    *out = v; *n = cnt;
    return 0;
}

/* ---------------- filters ---------------- */
int store_filter_add(const char *kind, const char *value)
{
    const char *tbl = str_eq(kind, "mac") ? "mac_filter" : "ssid_filter";
    char sql[128];
    snprintf(sql, sizeof sql, "INSERT OR IGNORE INTO %s(value) VALUES(?)", tbl);
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    if (sqlite3_prepare_v2(g_state, sql, -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, value, -1, SQLITE_TRANSIENT);
        rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int store_filter_del(const char *kind, const char *value)
{
    const char *tbl = str_eq(kind, "mac") ? "mac_filter" : "ssid_filter";
    char sql[128];
    if (value && *value) snprintf(sql, sizeof sql, "DELETE FROM %s WHERE value=?", tbl);
    else snprintf(sql, sizeof sql, "DELETE FROM %s", tbl);
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    if (sqlite3_prepare_v2(g_state, sql, -1, &st, NULL) == SQLITE_OK) {
        if (value && *value) sqlite3_bind_text(st, 1, value, -1, SQLITE_TRANSIENT);
        rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int store_filter_clear(const char *kind) { return store_filter_del(kind, ""); }

int store_filter_list(const char *kind, char ***out, int *n)
{
    const char *tbl = str_eq(kind, "mac") ? "mac_filter" : "ssid_filter";
    char sql[128];
    snprintf(sql, sizeof sql, "SELECT value FROM %s ORDER BY rowid", tbl);
    *out = NULL; *n = 0;
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int cap = 16, cnt = 0;
    char **v = xmalloc(sizeof(char *) * (size_t)cap);
    if (sqlite3_prepare_v2(g_state, sql, -1, &st, NULL) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            if (cnt == cap) { cap *= 2; v = xrealloc(v, sizeof(char *) * (size_t)cap); }
            v[cnt++] = xstrdup((const char *)sqlite3_column_text(st, 0));
        }
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    *out = v; *n = cnt;
    return 0;
}

/* ---------------- previous clients ---------------- */
int store_prevclient_add(const char *mac, const char *ssid)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    if (sqlite3_prepare_v2(g_state,
        "INSERT INTO prev_clients(mac,ssid,last_seen) VALUES(?,?,?)"
        " ON CONFLICT(mac) DO UPDATE SET ssid=excluded.ssid,last_seen=excluded.last_seen",
        -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, mac, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 2, ssid ? ssid : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(st, 3, now_sec());
        rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int store_prevclient_list(char ***macs, char ***ssids, int *n)
{
    *macs = NULL; *ssids = NULL; *n = 0;
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int cap = 16, cnt = 0;
    char **m = xmalloc(sizeof(char *) * (size_t)cap);
    char **s = xmalloc(sizeof(char *) * (size_t)cap);
    if (sqlite3_prepare_v2(g_state, "SELECT mac,ssid FROM prev_clients ORDER BY last_seen DESC", -1, &st, NULL) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            if (cnt == cap) {
                cap *= 2;
                m = xrealloc(m, sizeof(char *) * (size_t)cap);
                s = xrealloc(s, sizeof(char *) * (size_t)cap);
            }
            m[cnt] = xstrdup((const char *)sqlite3_column_text(st, 0));
            s[cnt] = xstrdup((const char *)sqlite3_column_text(st, 1));
            cnt++;
        }
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    *macs = m; *ssids = s; *n = cnt;
    return 0;
}

int store_prevclient_del(const char *mac)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    if (sqlite3_prepare_v2(g_state, "DELETE FROM prev_clients WHERE mac=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, mac, -1, SQLITE_TRANSIENT);
        rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

/* ---------------- settings ---------------- */
char *store_setting_get(const char *key, const char *def)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    char *out = NULL;
    if (sqlite3_prepare_v2(g_state, "SELECT value FROM settings WHERE key=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW)
            out = xstrdup((const char *)sqlite3_column_text(st, 0));
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return out ? out : xstrdup(def ? def : "");
}

int store_setting_set(const char *key, const char *value)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    if (sqlite3_prepare_v2(g_state,
        "INSERT INTO settings(key,value) VALUES(?,?)"
        " ON CONFLICT(key) DO UPDATE SET value=excluded.value", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 2, value ? value : "", -1, SQLITE_TRANSIENT);
        rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int store_setting_getb(const char *key, int def)
{
    char *v = store_setting_get(key, def ? "1" : "0");
    int b = str_ieq(v, "1") || str_ieq(v, "true") || str_ieq(v, "on");
    free(v);
    return b;
}

int store_setting_setb(const char *key, int val)
{
    return store_setting_set(key, val ? "1" : "0");
}

/* ---------------- recon rows ---------------- */
int store_recon_ap(int scan_id, const char *ssid, const char *bssid,
                   unsigned long long enc, int hidden, int channel, int signal,
                   int wps, int mfp, int probes)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    const char *sql =
        "INSERT INTO aps(scan_id,ssid,bssid,encryption,hidden,channel,signal,wps,"
        "first_seen,last_seen,probes,mfp,record_hash)"
        " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,0)"
        " ON CONFLICT(scan_id,bssid) DO UPDATE SET"
        " ssid=excluded.ssid, encryption=excluded.encryption, hidden=excluded.hidden,"
        " channel=excluded.channel, signal=excluded.signal, wps=excluded.wps,"
        " last_seen=excluded.last_seen, mfp=excluded.mfp,"
        " probes=aps.probes+1";
    long long now = now_sec();
    if (sqlite3_prepare_v2(g_recon, sql, -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, scan_id);
        sqlite3_bind_text(st, 2, ssid ? ssid : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 3, bssid, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(st, 4, (sqlite3_int64)enc);
        sqlite3_bind_int(st, 5, hidden);
        sqlite3_bind_int(st, 6, channel);
        sqlite3_bind_int(st, 7, signal);
        sqlite3_bind_int(st, 8, wps);
        sqlite3_bind_int64(st, 9, now);
        sqlite3_bind_int64(st, 10, now);
        sqlite3_bind_int(st, 11, probes > 0 ? probes : 1);
        sqlite3_bind_int(st, 12, mfp);
        rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
        if (rc) {
            /* The stock firmware's recon.db has PRIMARY KEY(scan_id,ssid,bssid),
               which does not match our ON CONFLICT target. Fall back to a
               schema-agnostic replace so both layouts work. */
            sqlite3_finalize(st);
            st = NULL;
            const char *sql2 =
                "INSERT OR REPLACE INTO aps(scan_id,ssid,bssid,encryption,hidden,channel,"
                "signal,wps,first_seen,last_seen,probes,mfp,record_hash)"
                " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,0)";
            if (sqlite3_prepare_v2(g_recon, sql2, -1, &st, NULL) == SQLITE_OK) {
                sqlite3_bind_int(st, 1, scan_id);
                sqlite3_bind_text(st, 2, ssid ? ssid : "", -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(st, 3, bssid, -1, SQLITE_TRANSIENT);
                sqlite3_bind_int64(st, 4, (sqlite3_int64)enc);
                sqlite3_bind_int(st, 5, hidden);
                sqlite3_bind_int(st, 6, channel);
                sqlite3_bind_int(st, 7, signal);
                sqlite3_bind_int(st, 8, wps);
                sqlite3_bind_int64(st, 9, now);
                sqlite3_bind_int64(st, 10, now);
                sqlite3_bind_int(st, 11, probes > 0 ? probes : 1);
                sqlite3_bind_int(st, 12, mfp);
                rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
            }
        }
        if (st) sqlite3_finalize(st);
        if (rc) LOGE("recon ap insert %s: %s", bssid, sqlite3_errmsg(g_recon));
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int store_recon_client(int scan_id, const char *mac, const char *bssid,
                       const char *ssid, int broadcast, int direct, int signal)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    const char *sql =
        "INSERT INTO clients(scan_id,mac,bssid,first_seen,last_seen,broadcast_probes,"
        "direct_probes,record_hash) VALUES(?,?,?,?,?,?,?,?)"
        " ON CONFLICT(scan_id,mac) DO UPDATE SET"
        " bssid=CASE WHEN excluded.bssid!='' THEN excluded.bssid ELSE clients.bssid END,"
        " last_seen=excluded.last_seen,"
        " broadcast_probes=clients.broadcast_probes+excluded.broadcast_probes,"
        " direct_probes=clients.direct_probes+excluded.direct_probes";
    if (sqlite3_prepare_v2(g_recon, sql, -1, &st, NULL) == SQLITE_OK) {
        long long now = now_sec();
        sqlite3_bind_int(st, 1, scan_id);
        sqlite3_bind_text(st, 2, mac, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 3, bssid ? bssid : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(st, 4, now);
        sqlite3_bind_int64(st, 5, now);
        sqlite3_bind_int(st, 6, broadcast);
        sqlite3_bind_int(st, 7, direct);
        sqlite3_bind_int(st, 8, signal);
        rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    (void)ssid;
    return rc;
}

int store_recon_counts(int scan_id, int *aps, int *clients)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    *aps = *clients = 0;
    if (sqlite3_prepare_v2(g_recon, "SELECT count(*) FROM aps WHERE scan_id=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, scan_id);
        if (sqlite3_step(st) == SQLITE_ROW) *aps = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    if (sqlite3_prepare_v2(g_recon, "SELECT count(*) FROM clients WHERE scan_id=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, scan_id);
        if (sqlite3_step(st) == SQLITE_ROW) *clients = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return 0;
}

static int sort_ok(const char *c)
{
    static const char *allowed[] = {"ssid","bssid","channel","encryption","signal",
        "hidden","wps","mfp","last_seen","first_seen","probes","mac","clients",
        "broadcast_probes","direct_probes"};
    for (size_t i = 0; i < sizeof(allowed)/sizeof(allowed[0]); i++)
        if (str_eq(c, allowed[i])) return 1;
    return 0;
}

static jval *ap_row_json(sqlite3_stmt *st, int scan_id)
{
    jval *o = json_obj();
    json_obj_setint(o, "scan_id", scan_id);
    json_obj_setstr(o, "ssid", (const char *)sqlite3_column_text(st, 0));
    json_obj_setstr(o, "bssid", (const char *)sqlite3_column_text(st, 1));
    json_obj_setint(o, "encryption", sqlite3_column_int64(st, 2));
    json_obj_setint(o, "hidden", sqlite3_column_int(st, 3));
    json_obj_setint(o, "channel", sqlite3_column_int(st, 4));
    json_obj_setint(o, "signal", sqlite3_column_int(st, 5));
    json_obj_setint(o, "wps", sqlite3_column_int(st, 6));
    json_obj_setint(o, "mfp", sqlite3_column_int(st, 7));
    json_obj_setint(o, "first_seen", sqlite3_column_int64(st, 8));
    json_obj_setint(o, "last_seen", sqlite3_column_int64(st, 9));
    json_obj_setint(o, "probes", sqlite3_column_int(st, 10));
    json_obj_set(o, "clients", json_arr());
    return o;
}

int store_recon_ap_list(int scan_id, const char *search, int page, int page_size,
                        const char *sort_col, const char *sort_dir,
                        jval *aps, int *total)
{
    char sql[512];
    const char *col = sort_ok(sort_col) ? sort_col : "last_seen";
    const char *dir = str_ieq(sort_dir, "asc") ? "ASC" : "DESC";
    int lim = page_size > 0 ? page_size : 0;
    int off = page > 0 ? page * page_size : 0;
    snprintf(sql, sizeof(sql),
        "SELECT ssid,bssid,encryption,hidden,channel,signal,wps,mfp,first_seen,last_seen,probes"
        " FROM aps WHERE scan_id=? AND (ssid LIKE ? OR bssid LIKE ?)"
        " ORDER BY %s %s LIMIT ? OFFSET ?", col, dir);
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int n = 0;
    if (sqlite3_prepare_v2(g_recon, sql, -1, &st, NULL) == SQLITE_OK) {
        char like[300];
        snprintf(like, sizeof(like), "%%%s%%", search ? search : "");
        sqlite3_bind_int(st, 1, scan_id);
        sqlite3_bind_text(st, 2, like, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 3, like, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(st, 4, lim);
        sqlite3_bind_int(st, 5, off);
        while (sqlite3_step(st) == SQLITE_ROW) {
            json_arr_add(aps, ap_row_json(st, scan_id));
            n++;
        }
        sqlite3_finalize(st);
    }
    if (sqlite3_prepare_v2(g_recon,
        "SELECT count(*) FROM aps WHERE scan_id=? AND (ssid LIKE ? OR bssid LIKE ?)",
        -1, &st, NULL) == SQLITE_OK) {
        char like[300];
        snprintf(like, sizeof(like), "%%%s%%", search ? search : "");
        sqlite3_bind_int(st, 1, scan_id);
        sqlite3_bind_text(st, 2, like, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 3, like, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW) *total = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return n;
}

int store_recon_client_list(int scan_id, const char *search, int page, int page_size,
                            const char *sort_col, const char *sort_dir,
                            jval *clients, int *total)
{
    char sql[512];
    const char *col = sort_ok(sort_col) ? sort_col : "last_seen";
    const char *dir = str_ieq(sort_dir, "asc") ? "ASC" : "DESC";
    int lim = page_size > 0 ? page_size : 0;
    int off = page > 0 ? page * page_size : 0;
    snprintf(sql, sizeof(sql),
        "SELECT c.mac,c.bssid,c.first_seen,c.last_seen,c.broadcast_probes,"
        "c.direct_probes,COALESCE(a.ssid,'') FROM clients c"
        " LEFT JOIN aps a ON a.scan_id=c.scan_id AND a.bssid=c.bssid"
        " WHERE c.scan_id=? AND (c.mac LIKE ? OR a.ssid LIKE ?)"
        " ORDER BY %s %s LIMIT ? OFFSET ?", col, dir);
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int n = 0;
    if (sqlite3_prepare_v2(g_recon, sql, -1, &st, NULL) == SQLITE_OK) {
        char like[300];
        snprintf(like, sizeof(like), "%%%s%%", search ? search : "");
        sqlite3_bind_int(st, 1, scan_id);
        sqlite3_bind_text(st, 2, like, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 3, like, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(st, 4, lim);
        sqlite3_bind_int(st, 5, off);
        while (sqlite3_step(st) == SQLITE_ROW) {
            jval *o = json_obj();
            const char *mac = (const char *)sqlite3_column_text(st, 0);
            json_obj_setstr(o, "mac", mac);
            json_obj_setstr(o, "client_mac", mac);
            json_obj_setstr(o, "bssid", (const char *)sqlite3_column_text(st, 1));
            json_obj_setstr(o, "ssid", (const char *)sqlite3_column_text(st, 6));
            json_obj_setint(o, "first_seen", sqlite3_column_int64(st, 2));
            json_obj_setint(o, "last_seen", sqlite3_column_int64(st, 3));
            json_obj_setint(o, "broadcast_probes", sqlite3_column_int(st, 4));
            json_obj_setint(o, "direct_probes", sqlite3_column_int(st, 5));
            json_obj_setint(o, "scan_id", scan_id);
            json_arr_add(clients, o);
            n++;
        }
        sqlite3_finalize(st);
    }
    if (sqlite3_prepare_v2(g_recon,
        "SELECT count(*) FROM clients WHERE scan_id=? AND mac LIKE ?", -1, &st, NULL) == SQLITE_OK) {
        char like[300];
        snprintf(like, sizeof(like), "%%%s%%", search ? search : "");
        sqlite3_bind_int(st, 1, scan_id);
        sqlite3_bind_text(st, 2, like, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW) *total = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return n;
}

int store_recon_summary(int scan_id, jval *out)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int aps = 0, clients = 0, assoc = 0;
    if (sqlite3_prepare_v2(g_recon, "SELECT count(*) FROM aps WHERE scan_id=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, scan_id);
        if (sqlite3_step(st) == SQLITE_ROW) aps = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    if (sqlite3_prepare_v2(g_recon, "SELECT count(*) FROM clients WHERE scan_id=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, scan_id);
        if (sqlite3_step(st) == SQLITE_ROW) clients = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    if (sqlite3_prepare_v2(g_recon,
        "SELECT count(*) FROM clients WHERE scan_id=? AND bssid!='' AND bssid!='FF:FF:FF:FF:FF:FF'",
        -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, scan_id);
        if (sqlite3_step(st) == SQLITE_ROW) assoc = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    jval *channels = json_obj();
    if (sqlite3_prepare_v2(g_recon,
        "SELECT channel,count(*) FROM aps WHERE scan_id=? GROUP BY channel", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, scan_id);
        while (sqlite3_step(st) == SQLITE_ROW) {
            char key[16];
            snprintf(key, sizeof key, "%d", sqlite3_column_int(st, 0));
            json_obj_setint(channels, key, sqlite3_column_int(st, 1));
        }
        sqlite3_finalize(st);
    }
    jval *enc = json_obj();
    if (sqlite3_prepare_v2(g_recon,
        "SELECT encryption,count(*) FROM aps WHERE scan_id=? GROUP BY encryption", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, scan_id);
        while (sqlite3_step(st) == SQLITE_ROW) {
            char key[32];
            snprintf(key, sizeof key, "%lld", (long long)sqlite3_column_int64(st, 0));
            json_obj_setint(enc, key, sqlite3_column_int(st, 1));
        }
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    json_obj_set(out, "channels", channels);
    json_obj_set(out, "encryption", enc);
    json_obj_setint(out, "numAps", aps);
    json_obj_setint(out, "numClients", clients);
    json_obj_setint(out, "numAssociatedClients", assoc);
    json_obj_setint(out, "numUnassociatedClients", clients - assoc);
    json_obj_setint(out, "numOutOfRangeClients", 0);
    return 0;
}

int store_recon_tag_add(int scan_id, const char *bssid, int tag_number, int tag_length,
                        const void *data, int tag_id)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    if (sqlite3_prepare_v2(g_recon,
        "INSERT INTO tagged_parameters(scan_id,bssid,tag_number,tag_length,tag_data,"
        "tag_id,tag_hash,updated_at,update_count) VALUES(?,?,?,?,?,?,0,?,1)"
        " ON CONFLICT(scan_id,bssid,tag_id) DO UPDATE SET tag_data=excluded.tag_data,"
        " updated_at=excluded.updated_at, update_count=tagged_parameters.update_count+1",
        -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, scan_id);
        sqlite3_bind_text(st, 2, bssid, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(st, 3, tag_number);
        sqlite3_bind_int(st, 4, tag_length);
        sqlite3_bind_blob(st, 5, data, tag_length, SQLITE_TRANSIENT);
        sqlite3_bind_int(st, 6, tag_id);
        sqlite3_bind_int64(st, 7, now_sec());
        rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

int store_recon_tags(int scan_id, const char *bssid, jval *arr)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(g_recon,
        "SELECT tag_number,tag_length,tag_data,tag_id FROM tagged_parameters"
        " WHERE scan_id=? AND bssid=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, scan_id);
        sqlite3_bind_text(st, 2, bssid, -1, SQLITE_TRANSIENT);
        while (sqlite3_step(st) == SQLITE_ROW) {
            jval *o = json_obj();
            json_obj_setint(o, "tag_number", sqlite3_column_int(st, 0));
            json_obj_setint(o, "tag_length", sqlite3_column_int(st, 1));
            json_obj_setint(o, "tag_id", sqlite3_column_int(st, 3));
            const unsigned char *d = sqlite3_column_blob(st, 2);
            int dl = sqlite3_column_bytes(st, 2);
            char *hex = xmalloc((size_t)dl * 2 + 1);
            hex_encode(d, (size_t)dl, hex);
            json_obj_setstr(o, "tag_data", hex);
            free(hex);
            json_arr_add(arr, o);
        }
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return 0;
}

int store_handshake_add(int scan_id, const char *bssid, const char *client, int part_mask, int beacon)
{
    pthread_mutex_lock(&g_lock);
    sqlite3_stmt *st = NULL;
    int rc = -1;
    if (sqlite3_prepare_v2(g_recon,
        "INSERT INTO handshakes(scan_id,bssid,client,part_mask,beacon) VALUES(?,?,?,?,?)"
        " ON CONFLICT(scan_id,bssid,part_mask) DO UPDATE SET client=excluded.client",
        -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, scan_id);
        sqlite3_bind_text(st, 2, bssid, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 3, client ? client : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(st, 4, part_mask);
        sqlite3_bind_int(st, 5, beacon);
        rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
        sqlite3_finalize(st);
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}
