/* pineap.c - control client for the PineAP daemon
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "app.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>

#define PINEAP_SOCK "/var/run/pineapd.sock"

int pineap_running(void)
{
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return 0;
    struct sockaddr_un sa;
    memset(&sa, 0, sizeof(sa));
    sa.sun_family = AF_UNIX;
    snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", rooted(PINEAP_SOCK));
    int ok = connect(fd, (struct sockaddr *)&sa, sizeof(sa)) == 0;
    close(fd);
    return ok;
}

char *pineap_request(const char *cmd, jval *args)
{
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return NULL;
    struct sockaddr_un sa;
    memset(&sa, 0, sizeof(sa));
    sa.sun_family = AF_UNIX;
    snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", rooted(PINEAP_SOCK));
    if (connect(fd, (struct sockaddr *)&sa, sizeof(sa))) {
        close(fd);
        return NULL;
    }
    jval *o = json_obj();
    json_obj_setstr(o, "cmd", cmd);
    if (args) json_obj_set(o, "args", args); /* takes ownership */
    char *s = json_dump(o);
    json_free(o);
    buf_t req; buf_init(&req);
    buf_adds(&req, s);
    buf_addc(&req, '\n');
    free(s);
    if (write(fd, req.data, req.len) < 0) { buf_free(&req); close(fd); return NULL; }
    buf_free(&req);
    buf_t resp; buf_init(&resp);
    char c;
    struct timeval tv = {10, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    while (read(fd, &c, 1) == 1) {
        if (c == '\n') break;
        buf_addc(&resp, c);
        if (resp.len > 4 * 1024 * 1024) break;
    }
    close(fd);
    if (!resp.len) { buf_free(&resp); return NULL; }
    return buf_steal(&resp);
}

int pineap_start(void)
{
    if (pineap_running()) return 0;
    if (is_mock()) return 0;
    if (fork() == 0) {
        setsid();
        execl("/usr/sbin/pineapd", "pineapd", (char *)NULL);
        _exit(127);
    }
    for (int i = 0; i < 30; i++) {
        usleep(100000);
        if (pineap_running()) return 0;
    }
    return -1;
}

int pineap_stop(void)
{
    jval *args = json_obj();
    char *r = pineap_request("stop", args);
    free(r);
    usleep(200000);
    return 0;
}

int pineap_notify_config(void)
{
    if (!pineap_running()) return -1;
    char *r = pineap_request("reload_config", NULL);
    free(r);
    return 0;
}

int pineap_init(void)
{
    /* The daemon is started by procd on the device; in tests we spawn it
       lazily on first use. */
    return 0;
}
