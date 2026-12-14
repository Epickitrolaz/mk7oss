/* auth.c - users, sessions and signed tokens
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "app.h"

#include <ctype.h>
#include <sys/stat.h>
#include <time.h>

#define USERS_FILE "/etc/pineapple/mk7oss/users"
#define SHADOW     "/etc/shadow"

typedef struct {
    char user[64];
    char hash[256];
} user_ent;

static user_ent g_users[16];
static int g_nusers;
static int g_sessions;

static void users_load(void)
{
    g_nusers = 0;
    size_t len = 0;
    char *data = read_file(rooted(USERS_FILE), &len);
    if (!data) return;
    char **lines = NULL;
    int n = str_split(data, '\n', &lines, 0);
    for (int i = 0; i < n && g_nusers < 16; i++) {
        char *l = str_trim(lines[i]);
        char *c = strchr(l, ':');
        if (!c || l[0] == '#') continue;
        *c = 0;
        snprintf(g_users[g_nusers].user, sizeof(g_users[0].user), "%s", l);
        snprintf(g_users[g_nusers].hash, sizeof(g_users[0].hash), "%s", c + 1);
        g_nusers++;
    }
    str_freev(lines, n);
    free(data);
}

static void users_save(void)
{
    buf_t b; buf_init(&b);
    for (int i = 0; i < g_nusers; i++)
        buf_printf(&b, "%s:%s\n", g_users[i].user, g_users[i].hash);
    mkdir_p(rooted(MK7_STATE), 0700);
    write_file(rooted(USERS_FILE), b.data, b.len);
    chmod(rooted(USERS_FILE), 0600);
    buf_free(&b);
}

static const char *shadow_hash(const char *user)
{
    static char out[256];
    size_t len = 0;
    char *data = read_file(rooted(SHADOW), &len);
    if (!data) return NULL;
    out[0] = 0;
    char **lines = NULL;
    int n = str_split(data, '\n', &lines, 0);
    for (int i = 0; i < n; i++) {
        if (str_startswith(lines[i], user) && lines[i][strlen(user)] == ':') {
            char *c = strchr(lines[i], ':');
            char *e = c ? strchr(c + 1, ':') : NULL;
            if (c && e) {
                size_t l = (size_t)(e - c - 1);
                if (l >= sizeof(out)) l = sizeof(out) - 1;
                memcpy(out, c + 1, l); out[l] = 0;
            }
            break;
        }
    }
    str_freev(lines, n);
    free(data);
    return out[0] ? out : NULL;
}

static const char *user_hash(const char *user)
{
    for (int i = 0; i < g_nusers; i++)
        if (str_eq(g_users[i].user, user)) return g_users[i].hash;
    return NULL;
}

static int verify_hash(const char *pass, const char *hash)
{
    if (!hash || !*hash) return 0;
    if (hash[0] == '!' || hash[0] == '*') return 0;
    if (!strncmp(hash, "$1$", 3)) return md5crypt_verify(pass, hash);
    if (!strncmp(hash, "$5$", 3)) return sha2crypt_verify(pass, hash, 256);
    if (!strncmp(hash, "$6$", 3)) return sha2crypt_verify(pass, hash, 512);
    return 0;
}

int auth_verify_password(const char *user, const char *pass)
{
    /* /etc/shadow is authoritative: the stock setup flow and SSH both use it. */
    const char *sh = shadow_hash(user);
    if (sh && verify_hash(pass, sh)) return 1;
    const char *h = user_hash(user);
    return verify_hash(pass, h);
}

int auth_set_password(const char *user, const char *pass, char *err, size_t errlen)
{
    if (!user || !*user) { if (err) snprintf(err, errlen, "No user"); return -1; }
    if (!pass || strlen(pass) < 8 || strlen(pass) > 63) {
        if (err) snprintf(err, errlen, "Password must be between 8 and 63 characters");
        return -1;
    }
    /* Keep the crypt scheme the system already uses so SSH stays happy. */
    const char *cur = shadow_hash(user);
    int scheme = 512;
    if (cur && !strncmp(cur, "$1$", 3)) scheme = 1;
    else if (cur && !strncmp(cur, "$5$", 3)) scheme = 256;
    char salt[17];
    char *rnd = random_hex(8);
    snprintf(salt, sizeof(salt), "%.16s", rnd);
    free(rnd);
    char *hash;
    if (scheme == 1) hash = md5crypt(pass, salt);
    else hash = sha2crypt(pass, salt, scheme);

    int found = 0;
    for (int i = 0; i < g_nusers; i++) {
        if (str_eq(g_users[i].user, user)) {
            snprintf(g_users[i].hash, sizeof(g_users[0].hash), "%s", hash);
            found = 1;
        }
    }
    if (!found && g_nusers < 16) {
        snprintf(g_users[g_nusers].user, sizeof(g_users[0].user), "%s", user);
        snprintf(g_users[g_nusers].hash, sizeof(g_users[0].hash), "%s", hash);
        g_nusers++;
    }
    users_save();

    /* keep the system account in sync so SSH/console accept the password */
    size_t len = 0;
    char *data = read_file(rooted(SHADOW), &len);
    if (data) {
        buf_t b; buf_init(&b);
        char **lines = NULL;
        int n = str_split(data, '\n', &lines, 0);
        for (int i = 0; i < n; i++) {
            if (!*lines[i]) continue;
            if (str_startswith(lines[i], user) && lines[i][strlen(user)] == ':') {
                char **f = NULL;
                int nf = str_split(lines[i], ':', &f, 0);
                buf_printf(&b, "%s:%s", f[0], hash);
                for (int k = 2; k < nf; k++) { buf_addc(&b, ':'); buf_adds(&b, f[k]); }
                buf_addc(&b, '\n');
                str_freev(f, nf);
            } else {
                buf_adds(&b, lines[i]);
                buf_addc(&b, '\n');
            }
        }
        str_freev(lines, n);
        free(data);
        write_file(rooted(SHADOW), b.data, b.len);
        buf_free(&b);
    }
    free(hash);
    return 0;
}

static void ensure_default_user(void)
{
    users_load();
    /* Import the real root hash from /etc/shadow. Never replace an existing
       system password with the factory default. */
    const char *root_sh = shadow_hash("root");
    if (root_sh && root_sh[0] == '$') {
        int found = 0;
        for (int i = 0; i < g_nusers; i++) {
            if (str_eq(g_users[i].user, "root")) {
                if (!str_eq(g_users[i].hash, root_sh)) {
                    snprintf(g_users[i].hash, sizeof(g_users[0].hash), "%s", root_sh);
                    users_save();
                }
                found = 1;
            }
        }
        if (!found && g_nusers < 16) {
            snprintf(g_users[g_nusers].user, sizeof(g_users[0].user), "root");
            snprintf(g_users[g_nusers].hash, sizeof(g_users[0].hash), "%s", root_sh);
            g_nusers++;
            users_save();
        }
        return;
    }
    if (g_nusers > 0) return;
    const char *pw = getenv("MK7_INIT_PASSWORD");
    if (!pw || !*pw) pw = "hak5pineapple";
    char salt[17];
    char *rnd = random_hex(8);
    snprintf(salt, sizeof(salt), "%.16s", rnd);
    free(rnd);
    char *hash = sha2crypt(pw, salt, 512);
    snprintf(g_users[0].user, sizeof(g_users[0].user), "root");
    snprintf(g_users[0].hash, sizeof(g_users[0].hash), "%s", hash);
    g_nusers = 1;
    users_save();
    free(hash);
}

int auth_init(void)
{
    mkdir_p(rooted(MK7_STATE), 0700);
    ensure_default_user();
    return 0;
}

static char *token_sign(const char *payload)
{
    unsigned char mac[32];
    hmac_sha256(g_app.secret, strlen(g_app.secret), payload, strlen(payload), mac);
    char *sig = b64_encode(mac, 32);
    char *tok = xasprintf("%s.%s", payload, sig);
    free(sig);
    return tok;
}

char *auth_login(const char *user, const char *pass)
{
    if (!auth_verify_password(user, pass)) return NULL;
    time_t exp = now_sec() + (g_app.token_ttl > 0 ? g_app.token_ttl : 172800);
    char iso[64];
    iso8601(exp, iso, sizeof(iso));
    jval *p = json_obj();
    json_obj_setstr(p, "User", user);
    json_obj_setstr(p, "Expiry", iso);
    json_obj_setstr(p, "ServerId", g_app.server_id);
    char *pj = json_dump(p);
    json_free(p);
    char *raw = b64_encode((const unsigned char *)pj, strlen(pj));
    free(pj);
    char *tok = token_sign(raw);
    free(raw);
    g_sessions++;
    return tok;
}

static int token_validate(const char *tok, auth_ctx *ctx)
{
    if (!tok || !*tok) return 0;
    const char *dot = strrchr(tok, '.');
    if (!dot) return 0;
    size_t plen = (size_t)(dot - tok);
    char *payload = xstrndup(tok, plen);
    unsigned char mac[32];
    hmac_sha256(g_app.secret, strlen(g_app.secret), payload, plen, mac);
    char *sig = b64_encode(mac, 32);
    int ok = str_eq(sig, dot + 1);
    free(sig);
    if (!ok) { free(payload); return 0; }
    size_t dlen = 0;
    unsigned char *dec = b64_decode(payload, &dlen);
    free(payload);
    if (!dec) return 0;
    jval *v = json_parse((const char *)dec, dlen);
    free(dec);
    if (!v) return 0;
    const char *user = json_gets(v, "User", "");
    const char *expiry = json_gets(v, "Expiry", "");
    int valid = 0;
    if (*user) {
        struct tm tm;
        memset(&tm, 0, sizeof tm);
        if (strptime(expiry, "%Y-%m-%dT%H:%M:%S", &tm)) {
            time_t exp = timegm(&tm);
            valid = exp > now_sec();
        } else {
            valid = 0;
        }
    }
    if (ctx) {
        snprintf(ctx->user, sizeof(ctx->user), "%s", user);
        ctx->valid = valid;
        ctx->expiry = 0;
    }
    json_free(v);
    return valid;
}

int auth_check(http_req *req, auth_ctx *ctx)
{
    const char *auth = http_header_get(req, "Authorization");
    const char *tok = NULL;
    if (auth && str_startswith(auth, "Bearer ")) tok = auth + 7;
    if (!tok) {
        /* any AUTH_<serverid> cookie */
        const char *c = http_header_get(req, "Cookie");
        if (c) {
            static char cbuf[4096];
            const char *p = c;
            while (*p) {
                while (*p == ' ' || *p == ';') p++;
                if (str_startswith(p, "AUTH_")) {
                    const char *v = strchr(p, '=');
                    if (v) {
                        const char *e = strchr(v, ';');
                        size_t l = e ? (size_t)(e - v - 1) : strlen(v + 1);
                        if (l < sizeof(cbuf)) {
                            memcpy(cbuf, v + 1, l); cbuf[l] = 0; tok = cbuf;
                        }
                    }
                    break;
                }
                p = strchr(p, ';');
                if (!p) break;
                p++;
            }
        }
    }
    /* An explicit query token (WebSocket clients cannot set headers) wins
       over a stale AUTH_* cookie from another session. */
    if (tok && token_validate(tok, ctx)) return 1;
    tok = http_query_get(req, "token");
    if (!tok) return 0;
    return token_validate(tok, ctx);
}

int auth_session_count(void) { return g_sessions; }
