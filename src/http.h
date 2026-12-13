/* http.h - small HTTP/1.1 server with routing, SSE and WebSocket
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef MK7_HTTP_H
#define MK7_HTTP_H

#include "common.h"
#include <signal.h>
#include "json.h"

#define HTTP_MAX_HEADERS 64
#define HTTP_MAX_BODY   (64u * 1024 * 1024)

typedef struct {
    char *name;
    char *value;
} http_header;

typedef struct {
    char method[16];
    char *path;        /* decoded path, no query */
    char *raw_path;
    char *query;
    char *version;
    http_header headers[HTTP_MAX_HEADERS];
    int nheaders;
    char *body;
    size_t body_len;
    /* route parameters */
    const char *params[8];
    int nparams;
    /* connection */
    int fd;
    char peer[64];
    void *server;
    int keep_alive;
    int is_tls;        /* unused, reserved */
} http_req;

typedef struct {
    int status;
    buf_t headers;     /* extra headers, each line ended with \r\n */
    buf_t body;
    const char *content_type;
    int stream;        /* handler owns the socket after send */
    int no_body;
} http_res;

typedef int (*http_handler)(http_req *req, http_res *res);

typedef struct {
    const char *method;    /* GET/POST/PUT/DELETE or "*" */
    const char *pattern;   /* e.g. /api/notifications/{id}/displayed */
    http_handler handler;
    int auth;              /* require a valid session */
} http_route;

typedef struct {
    int port;
    const char *bind_addr;
    http_route *routes;
    int nroutes;
    const char *ui_dir;
    const char *ui_alt_dir;
    const char *ui_alt_prefix;
    const char *listen_unix;
    int (*auth_hook)(http_req *req); /* optional: returns 1 when authenticated */
} http_server;

void http_res_init(http_res *res);
void http_res_free(http_res *res);
void http_set_status(http_res *res, int code);
void http_add_header(http_res *res, const char *fmt, ...);
void http_send_json(http_req *req, http_res *res, int code, jval *v);
void http_send_error(http_req *req, http_res *res, int code, const char *msg);
void http_send_text(http_req *req, http_res *res, int code, const char *text);
const char *http_header_get(http_req *req, const char *name);
const char *http_query_get(http_req *req, const char *name);
const char *http_cookie_get(http_req *req, const char *name);
int  http_multipart_get(http_req *req, const char *field, const char **data,
                        size_t *len, char **filename);
int  http_server_run(http_server *srv);
int  http_server_start(http_server *srv); /* returns listen fd */
void http_server_accept_loop(http_server *srv, int lfd);
int  http_ws_upgrade(http_req *req, http_res *res);
int  http_ws_send(int fd, int opcode, const void *data, size_t len);
int  http_ws_recv(int fd, int *opcode, char **data, size_t *len);

extern int g_http_verbose;
extern volatile sig_atomic_t g_http_stop;

#endif
