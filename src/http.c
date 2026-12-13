/* http.c - small HTTP/1.1 server with routing, SSE and WebSocket
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "http.h"
#include "json.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>

int g_http_verbose = 0;
volatile sig_atomic_t g_http_stop = 0;

void http_res_init(http_res *res)
{
    memset(res, 0, sizeof(*res));
    res->status = 200;
    buf_init(&res->headers);
    buf_init(&res->body);
    res->content_type = "application/json";
}

void http_res_free(http_res *res)
{
    buf_free(&res->headers);
    buf_free(&res->body);
}

void http_set_status(http_res *res, int code) { res->status = code; }

void http_add_header(http_res *res, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    buf_vprintf(&res->headers, fmt, ap);
    va_end(ap);
    buf_adds(&res->headers, "\r\n");
}

static const char *status_text(int code)
{
    switch (code) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 301: return "Moved Permanently";
    case 302: return "Found";
    case 304: return "Not Modified";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 413: return "Payload Too Large";
    case 415: return "Unsupported Media Type";
    case 422: return "Unprocessable Entity";
    case 500: return "Internal Server Error";
    case 503: return "Service Unavailable";
    default: return "Unknown";
    }
}

static int write_all(int fd, const void *data, size_t len)
{
    const char *p = data;
    while (len) {
        ssize_t n = send(fd, p, len, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

static int send_response(http_req *req, http_res *res)
{
    char head[1024];
    char date[64];
    http_date(date, sizeof(date));
    const char *ctype = res->content_type ? res->content_type : "application/json";
    int n = snprintf(head, sizeof(head),
                     "HTTP/1.1 %d %s\r\n"
                     "Cache-Control: no-store,max-age=0\r\n"
                     "Content-Type: %s\r\n"
                     "Date: %s\r\n",
                     res->status, status_text(res->status), ctype, date);
    if (write_all(req->fd, head, (size_t)n)) return -1;
    if (res->headers.len && write_all(req->fd, res->headers.data, res->headers.len)) return -1;
    if (!res->no_body) {
        char cl[64];
        snprintf(cl, sizeof(cl), "Content-Length: %zu\r\n", res->body.len);
        if (write_all(req->fd, cl, strlen(cl))) return -1;
    }
    if (!res->no_body) {
        const char *conn = req->keep_alive ? "Connection: keep-alive\r\n"
                                           : "Connection: close\r\n";
        if (write_all(req->fd, conn, strlen(conn))) return -1;
    }
    if (write_all(req->fd, "\r\n", 2)) return -1;
    if (!res->no_body && res->body.len)
        if (write_all(req->fd, res->body.data, res->body.len)) return -1;
    return 0;
}

void http_send_json(http_req *req, http_res *res, int code, jval *v)
{
    res->status = code;
    res->content_type = "text/json";
    char *s = json_dump(v);
    buf_adds(&res->body, s);
    free(s);
    json_free(v);
    (void)req;
}

void http_send_text(http_req *req, http_res *res, int code, const char *text)
{
    res->status = code;
    res->content_type = "text/plain; charset=utf-8";
    buf_adds(&res->body, text ? text : "");
    (void)req;
}

void http_send_error(http_req *req, http_res *res, int code, const char *msg)
{
    jval *o = json_obj();
    json_obj_setstr(o, "error", msg ? msg : status_text(code));
    http_send_json(req, res, code, o);
}

const char *http_header_get(http_req *req, const char *name)
{
    for (int i = 0; i < req->nheaders; i++)
        if (str_ieq(req->headers[i].name, name)) return req->headers[i].value;
    return NULL;
}

const char *http_cookie_get(http_req *req, const char *name)
{
    const char *c = http_header_get(req, "Cookie");
    if (!c) return NULL;
    static char out[4096];
    const char *p = c;
    size_t nl = strlen(name);
    while (*p) {
        while (*p == ' ' || *p == ';') p++;
        if (!strncmp(p, name, nl) && p[nl] == '=') {
            const char *v = p + nl + 1;
            const char *e = strchr(v, ';');
            size_t l = e ? (size_t)(e - v) : strlen(v);
            if (l >= sizeof(out)) l = sizeof(out) - 1;
            memcpy(out, v, l); out[l] = 0;
            return out;
        }
        p = strchr(p, ';');
        if (!p) break;
        p++;
    }
    return NULL;
}

const char *http_query_get(http_req *req, const char *name)
{
    if (!req->query) return NULL;
    size_t nl = strlen(name);
    const char *p = req->query;
    static char out[4096];
    while (*p) {
        if (!strncmp(p, name, nl) && (p[nl] == '=' || !p[nl])) {
            if (p[nl] == '=') {
                const char *v = p + nl + 1;
                const char *e = strchr(v, '&');
                size_t l = e ? (size_t)(e - v) : strlen(v);
                if (l >= sizeof(out)) l = sizeof(out) - 1;
                memcpy(out, v, l); out[l] = 0;
                static char dec[4096];
                char *d = url_decode(out);
                snprintf(dec, sizeof(dec), "%s", d);
                free(d);
                return dec;
            }
            return "";
        }
        p = strchr(p, '&');
        if (!p) break;
        p++;
    }
    return NULL;
}

static int header_line_cb(const char *line, void *ctx)
{
    (void)line; (void)ctx;
    return 0;
}
int (*g_unused_header_cb)(const char *, void *) = header_line_cb;

static int read_line(int fd, buf_t *b, int maxlen)
{
    for (;;) {
        char c;
        ssize_t n = recv(fd, &c, 1, 0);
        if (n <= 0) return -1;
        if (c == '\n') break;
        if (c != '\r') buf_addc(b, c);
        if ((int)b->len > maxlen) return -1;
    }
    return 0;
}

static int read_exact(int fd, char *dst, size_t len)
{
    size_t got = 0;
    while (got < len) {
        ssize_t n = recv(fd, dst + got, len - got, 0);
        if (n <= 0) return -1;
        got += (size_t)n;
    }
    return 0;
}

/* Read a chunked body into res buffer. */
static char *read_chunked(int fd, size_t *outlen)
{
    buf_t b; buf_init(&b);
    for (;;) {
        buf_t line; buf_init(&line);
        if (read_line(fd, &line, 128)) { buf_free(&line); buf_free(&b); return NULL; }
        char *s = str_trim(line.data ? line.data : "");
        long sz = strtol(s, NULL, 16);
        buf_free(&line);
        if (sz <= 0) {
            /* consume trailer */
            for (;;) {
                buf_t t; buf_init(&t);
                if (read_line(fd, &t, 512)) { buf_free(&t); break; }
                int empty = t.len == 0;
                buf_free(&t);
                if (empty) break;
            }
            break;
        }
        if (sz > 64 * 1024 * 1024) { buf_free(&b); return NULL; }
        buf_reserve(&b, (size_t)sz);
        if (read_exact(fd, b.data + b.len, (size_t)sz)) { buf_free(&b); return NULL; }
        b.len += (size_t)sz;
        char crlf[2];
        if (read_exact(fd, crlf, 2)) { buf_free(&b); return NULL; }
    }
    *outlen = b.len;
    return buf_steal(&b);
}

static int parse_request(http_req *req)
{
    buf_t line; buf_init(&line);
    if (read_line(req->fd, &line, 8192) || !line.len) { buf_free(&line); return -1; }
    char *save = NULL;
    char *method = strtok_r(line.data, " ", &save);
    char *target = strtok_r(NULL, " ", &save);
    char *ver = strtok_r(NULL, " ", &save);
    if (!method || !target) { buf_free(&line); return -1; }
    snprintf(req->method, sizeof(req->method), "%s", method);
    req->version = xstrdup(ver ? ver : "HTTP/1.1");
    req->raw_path = xstrdup(target);
    char *q = strchr(target, '?');
    if (q) {
        req->query = xstrdup(q + 1);
        *q = 0;
    }
    req->path = url_decode(target);
    buf_free(&line);

    for (;;) {
        buf_t h; buf_init(&h);
        if (read_line(req->fd, &h, 16384)) { buf_free(&h); return -1; }
        if (!h.len) { buf_free(&h); break; }
        char *colon = strchr(h.data, ':');
        if (!colon) { buf_free(&h); continue; }
        *colon = 0;
        char *v = str_trim(colon + 1);
        char *k = str_trim(h.data);
        if (req->nheaders < HTTP_MAX_HEADERS) {
            req->headers[req->nheaders].name = xstrdup(k);
            req->headers[req->nheaders].value = xstrdup(v);
            req->nheaders++;
        }
        buf_free(&h);
    }

    const char *conn = http_header_get(req, "Connection");
    req->keep_alive = 1;
    if (conn && str_ieq(conn, "close")) req->keep_alive = 0;
    if (!strcmp(req->version, "HTTP/1.0")) req->keep_alive = 0;

    const char *te = http_header_get(req, "Transfer-Encoding");
    if (te && strstr(te, "chunked")) {
        req->body = read_chunked(req->fd, &req->body_len);
        if (!req->body) return -1;
    } else {
        const char *cl = http_header_get(req, "Content-Length");
        long long len = cl ? atoll(cl) : 0;
        if (len < 0 || len > HTTP_MAX_BODY) return -1;
        if (len > 0) {
            const char *expect = http_header_get(req, "Expect");
            if (expect && strstr(expect, "100-continue"))
                write_all(req->fd, "HTTP/1.1 100 Continue\r\n\r\n", 25);
            req->body = xmalloc((size_t)len + 1);
            if (read_exact(req->fd, req->body, (size_t)len)) return -1;
            req->body[len] = 0;
            req->body_len = (size_t)len;
        }
    }
    return 0;
}

static int route_match(const char *pattern, const char *path, const char **params,
                       int *nparams)
{
    const char *p = pattern, *s = path;
    int np = 0;
    if (!strcmp(pattern, "*")) return 1;
    while (*p) {
        if (*p == '{' || *p == ':') {
            char close = *p == '{' ? '}' : 0;
            const char *name = p + 1;
            const char *end = close ? strchr(name, close) : strchr(name, '/');
            if (!end) return 0;
            const char *seg = s;
            while (*s && *s != '/') s++;
            if (np < 8) {
                char *tmp = xstrndup(seg, (size_t)(s - seg));
                params[np] = tmp; /* leaked into per-request arena? freed below */
                np++;
            }
            p = close ? end + 1 : end;
            continue;
        }
        if (*p != *s) return 0;
        p++; s++;
    }
    if (*s) return 0;
    *nparams = np;
    return 1;
}

static void free_params(http_req *req)
{
    for (int i = 0; i < req->nparams; i++) free((void *)req->params[i]);
    req->nparams = 0;
}

static void serve_static_rel(http_req *req, http_res *res, const char *uidir,
                             const char *relpath)
{
    const char *rel = relpath ? relpath : "";
    while (*rel == '/') rel++;
    char *clean = xstrdup(rel);
    /* reject traversal */
    if (strstr(clean, "..")) {
        http_send_text(req, res, 403, "Forbidden");
        free(clean);
        return;
    }
    char *path = xasprintf("%s/%s", uidir, clean);
    if (clean[0] == 0 || dir_exists(path) || !file_exists(path)) {
        free(path);
        path = xasprintf("%s/index.html", uidir);
    }
    size_t len = 0;
    char *data = read_file(path, &len);
    if (!data) {
        http_send_text(req, res, 404, "Not Found");
        free(path); free(clean);
        return;
    }
    const char *ext = strrchr(path, '.');
    const char *ct = "application/octet-stream";
    if (ext) {
        if (!strcmp(ext, ".html")) ct = "text/html; charset=utf-8";
        else if (!strcmp(ext, ".js")) ct = "application/javascript";
        else if (!strcmp(ext, ".css")) ct = "text/css";
        else if (!strcmp(ext, ".json") || !strcmp(ext, ".webmanifest")) ct = "application/json";
        else if (!strcmp(ext, ".svg")) ct = "image/svg+xml";
        else if (!strcmp(ext, ".png")) ct = "image/png";
        else if (!strcmp(ext, ".ico")) ct = "image/x-icon";
        else if (!strcmp(ext, ".woff2")) ct = "font/woff2";
        else if (!strcmp(ext, ".txt")) ct = "text/plain; charset=utf-8";
    }
    /* firmware assets may be pre-compressed */
    if (len > 2 && (unsigned char)data[0] == 0x1f && (unsigned char)data[1] == 0x8b) {
        http_add_header(res, "Content-Encoding: gzip");
    }
    res->status = 200;
    res->content_type = ct;
    buf_add(&res->body, data, len);
    free(data);
    free(path);
    free(clean);
}

static void handle_conn(http_server *srv, int fd, const char *peer)
{
    struct timeval tv = {30, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);

    for (int iter = 0; iter < 100; iter++) {
        http_req req;
        memset(&req, 0, sizeof(req));
        req.fd = fd;
        snprintf(req.peer, sizeof(req.peer), "%s", peer);
        req.server = srv;
        if (parse_request(&req)) {
            for (int i = 0; i < req.nheaders; i++) {
                free(req.headers[i].name);
                free(req.headers[i].value);
            }
            free(req.path); free(req.raw_path); free(req.query); free(req.version);
            free(req.body);
            break;
        }
        http_res res;
        http_res_init(&res);
        int handled = 0;
        long long t0 = now_ms();
        for (int i = 0; i < srv->nroutes; i++) {
            http_route *r = &srv->routes[i];
            if (strcmp(r->method, "*") && strcmp(r->method, req.method)) continue;
            const char *params[8] = {0};
            int np = 0;
            if (!route_match(r->pattern, req.path, params, &np)) continue;
            req.nparams = 0;
            for (int k = 0; k < np; k++) req.params[req.nparams++] = params[k];
            if (r->auth && srv->auth_hook && !srv->auth_hook(&req)) {
                http_send_error(&req, &res, 401, "Error");
                free_params(&req);
                handled = 1;
                break;
            }
            int rc = r->handler(&req, &res);
            free_params(&req);
            if (rc == 2) { handled = 2; break; } /* handler took socket */
            handled = 1;
            break;
        }
        if (!handled && srv->ui_alt_dir && srv->ui_alt_prefix &&
            str_startswith(req.path, srv->ui_alt_prefix)) {
            serve_static_rel(&req, &res, srv->ui_alt_dir,
                             req.path + strlen(srv->ui_alt_prefix));
            handled = 1;
        } else if (!handled && srv->ui_alt_dir && !strcmp(req.path, "/mk7oss")) {
            http_add_header(&res, "Location: /mk7oss/");
            http_send_text(&req, &res, 302, "");
            handled = 1;
        } else if (!handled && srv->ui_dir &&
                   (req.path[0] == '/' && strncmp(req.path, "/api/", 5))) {
            serve_static_rel(&req, &res, srv->ui_dir, req.path);
            handled = 1;
        }
        if (!handled)
            http_send_error(&req, &res, 404, "Not Found");

        if (g_http_verbose)
            LOGI("%s %s %s -> %d (%lldms)", req.peer, req.method, req.path,
                 res.status, now_ms() - t0);
        if (handled != 2) {
            if (send_response(&req, &res)) {
                http_res_free(&res);
                /* cleanup */
                for (int i = 0; i < req.nheaders; i++) { free(req.headers[i].name); free(req.headers[i].value); }
                free(req.path); free(req.raw_path); free(req.query); free(req.version); free(req.body);
                break;
            }
        }
        int keep = req.keep_alive;
        http_res_free(&res);
        for (int i = 0; i < req.nheaders; i++) { free(req.headers[i].name); free(req.headers[i].value); }
        free(req.path); free(req.raw_path); free(req.query); free(req.version); free(req.body);
        if (handled == 2 || !keep) break;
    }
    close(fd);
}

typedef struct {
    http_server *srv;
    int fd;
    char peer[64];
} conn_arg;

static void *conn_thread(void *p)
{
    conn_arg *a = p;
    handle_conn(a->srv, a->fd, a->peer);
    free(a);
    return NULL;
}

int http_server_start(http_server *srv)
{
    int fd;
    if (srv->listen_unix) {
        fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) return -1;
        struct sockaddr_un sa;
        memset(&sa, 0, sizeof(sa));
        sa.sun_family = AF_UNIX;
        snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", srv->listen_unix);
        unlink(srv->listen_unix);
        if (bind(fd, (struct sockaddr *)&sa, sizeof(sa))) { close(fd); return -1; }
    } else {
        fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) return -1;
        int one = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        struct sockaddr_in sa;
        memset(&sa, 0, sizeof(sa));
        sa.sin_family = AF_INET;
        sa.sin_port = htons((uint16_t)srv->port);
        sa.sin_addr.s_addr = INADDR_ANY;
        if (srv->bind_addr && *srv->bind_addr)
            inet_pton(AF_INET, srv->bind_addr, &sa.sin_addr);
        if (bind(fd, (struct sockaddr *)&sa, sizeof(sa))) {
            LOGE("bind %s:%d: %s", srv->bind_addr ? srv->bind_addr : "*",
                 srv->port, strerror(errno));
            close(fd);
            return -1;
        }
    }
    if (listen(fd, 64)) { close(fd); return -1; }
    return fd;
}

int http_server_run(http_server *srv)
{
    int fd = http_server_start(srv);
    if (fd < 0) return -1;
    http_server_accept_loop(srv, fd);
    close(fd);
    return 0;
}

void http_server_accept_loop(http_server *srv, int lfd)
{
    while (!g_http_stop) {
        struct sockaddr_in sa;
        socklen_t sl = sizeof(sa);
        int fd = accept(lfd, (struct sockaddr *)&sa, &sl);
        if (fd < 0) {
            if (errno == EINTR) continue;
            break;
        }
        conn_arg *a = xcalloc(1, sizeof(*a));
        a->srv = srv;
        a->fd = fd;
        inet_ntop(AF_INET, &sa.sin_addr, a->peer, sizeof(a->peer));
        pthread_t th;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&attr, 512 * 1024);
        if (pthread_create(&th, &attr, conn_thread, a)) {
            conn_thread(a);
        }
        pthread_attr_destroy(&attr);
    }
}

/* ---------- multipart ---------- */
static const char *find_bytes(const char *h, size_t hl, const char *n, size_t nl)
{
    if (nl > hl) return NULL;
    for (size_t i = 0; i + nl <= hl; i++)
        if (!memcmp(h + i, n, nl)) return h + i;
    return NULL;
}

int http_multipart_get(http_req *req, const char *field, const char **data,
                       size_t *len, char **filename)
{
    *data = NULL; *len = 0; if (filename) *filename = NULL;
    const char *ct = http_header_get(req, "Content-Type");
    if (!ct) return -1;
    const char *bp = strstr(ct, "boundary=");
    if (!bp) return -1;
    bp += 9;
    if (*bp == '"') bp++;
    char boundary[128];
    size_t bi = 0;
    while (bp[bi] && bp[bi] != '"' && bp[bi] != ';' && bp[bi] != '\r' && bi < sizeof(boundary) - 3) {
        boundary[bi] = bp[bi]; bi++;
    }
    boundary[bi] = 0;
    char marker[140];
    snprintf(marker, sizeof(marker), "--%s", boundary);
    size_t ml = strlen(marker);
    const char *p = req->body, *end = req->body + req->body_len;
    while (p && p < end) {
        const char *m = find_bytes(p, (size_t)(end - p), marker, ml);
        if (!m) break;
        p = m + ml;
        if (p + 2 <= end && p[0] == '-' && p[1] == '-') break;
        while (p < end && (*p == '\r' || *p == '\n')) p++;
        const char *hdr_end = find_bytes(p, (size_t)(end - p), "\r\n\r\n", 4);
        if (!hdr_end) break;
        size_t hlen = (size_t)(hdr_end - p);
        char *hdr = xstrndup(p, hlen);
        char *body = (char *)hdr_end + 4;
        const char *next = find_bytes(body, (size_t)(end - body), marker, ml);
        if (!next) { free(hdr); break; }
        size_t blen = (size_t)(next - body);
        while (blen >= 2 && body[blen-1] == '\n' && body[blen-2] == '\r') blen -= 2;
        char *cd = strstr(hdr, "Content-Disposition:");
        char name[256] = "", fn[512] = "";
        if (cd) {
            char *q = strstr(cd, "name=\"");
            if (q) { q += 6; size_t i = 0; while (q[i] && q[i] != '"' && i < sizeof(name)-1) { name[i] = q[i]; i++; } name[i] = 0; }
            q = strstr(cd, "filename=\"");
            if (q) { q += 10; size_t i = 0; while (q[i] && q[i] != '"' && i < sizeof(fn)-1) { fn[i] = q[i]; i++; } fn[i] = 0; }
        }
        free(hdr);
        if (!strcmp(name, field)) {
            *data = body; *len = blen;
            if (filename) *filename = *fn ? xstrdup(fn) : NULL;
            return 0;
        }
        p = next;
    }
    return -1;
}

/* ---------- WebSocket ---------- */
int http_ws_upgrade(http_req *req, http_res *res)
{
    const char *key = http_header_get(req, "Sec-WebSocket-Key");
    if (!key) return -1;
    char combo[256];
    snprintf(combo, sizeof(combo), "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key);
    unsigned char dg[20];
    sha1(combo, strlen(combo), dg);
    char *accept = b64_encode(dg, 20);
    char head[512];
    snprintf(head, sizeof(head),
             "HTTP/1.1 101 Switching Protocols\r\n"
             "Upgrade: websocket\r\n"
             "Connection: Upgrade\r\n"
             "Sec-WebSocket-Accept: %s\r\n\r\n", accept);
    free(accept);
    if (write_all(req->fd, head, strlen(head))) return -1;
    res->stream = 1;
    return 0;
}

static int ws_write_frame(int fd, int opcode, const void *data, size_t len)
{
    unsigned char hdr[10];
    size_t hl = 2;
    hdr[0] = (unsigned char)(0x80 | opcode);
    if (len < 126) hdr[1] = (unsigned char)len;
    else if (len < 65536) { hdr[1] = 126; hdr[2] = (unsigned char)(len >> 8); hdr[3] = (unsigned char)len; hl = 4; }
    else { hdr[1] = 127; for (int i = 0; i < 8; i++) hdr[2+i] = (unsigned char)((uint64_t)len >> (8*(7-i))); hl = 10; }
    if (write_all(fd, hdr, hl)) return -1;
    return write_all(fd, data, len);
}

int http_ws_send(int fd, int opcode, const void *data, size_t len)
{
    return ws_write_frame(fd, opcode, data, len);
}

int http_ws_recv(int fd, int *opcode, char **data, size_t *len)
{
    unsigned char h[2];
    if (read_exact(fd, (char *)h, 2)) return -1;
    int fin = h[0] & 0x80, op = h[0] & 0x0f;
    int masked = h[1] & 0x80;
    uint64_t l = h[1] & 0x7f;
    if (l == 126) { unsigned char x[2]; if (read_exact(fd, (char *)x, 2)) return -1; l = (uint64_t)x[0] << 8 | x[1]; }
    else if (l == 127) { unsigned char x[8]; if (read_exact(fd, (char *)x, 8)) return -1; l = 0; for (int i = 0; i < 8; i++) l = (l << 8) | x[i]; }
    if (l > 8 * 1024 * 1024) return -1;
    unsigned char mask[4] = {0};
    if (masked && read_exact(fd, (char *)mask, 4)) return -1;
    char *buf = xmalloc((size_t)l + 1);
    if (l && read_exact(fd, buf, (size_t)l)) { free(buf); return -1; }
    buf[l] = 0;
    if (masked) for (uint64_t i = 0; i < l; i++) buf[i] ^= (char)mask[i & 3];
    (void)fin;
    *opcode = op;
    *data = buf;
    *len = (size_t)l;
    return 0;
}
