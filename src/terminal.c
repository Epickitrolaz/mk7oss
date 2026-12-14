/* terminal.c - WebSocket PTY shell (one session per connection)
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "app.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

static int pty_spawn(int *master, pid_t *pid)
{
    int m = posix_openpt(O_RDWR | O_NOCTTY);
    if (m < 0) return -1;
    if (grantpt(m) || unlockpt(m)) { close(m); return -1; }
    const char *slave_name = ptsname(m);
    if (!slave_name) { close(m); return -1; }
    int s = open(slave_name, O_RDWR | O_NOCTTY);
    if (s < 0) { close(m); return -1; }

    pid_t child = fork();
    if (child < 0) { close(s); close(m); return -1; }
    if (child == 0) {
        setsid();
        ioctl(s, TIOCSCTTY, 0);
        dup2(s, STDIN_FILENO);
        dup2(s, STDOUT_FILENO);
        dup2(s, STDERR_FILENO);
        if (s > 2) close(s);
        if (m > 2) close(m);
        setenv("TERM", "xterm-256color", 1);
        setenv("HOME", "/root", 1);
        setenv("PATH", "/usr/sbin:/usr/bin:/sbin:/bin", 1);
        setenv("PS1", "\\u@\\h:\\w# ", 1);
        execl("/bin/sh", "sh", "-i", (char *)NULL);
        _exit(127);
    }
    close(s);
    int flags = fcntl(m, F_GETFL, 0);
    if (flags >= 0) fcntl(m, F_SETFL, flags | O_NONBLOCK);
    struct winsize ws = { .ws_row = 24, .ws_col = 80 };
    ioctl(m, TIOCSWINSZ, &ws);
    *master = m;
    *pid = child;
    return 0;
}

static int pty_write_all(int fd, const char *data, size_t len)
{
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, data + off, len - off);
        if (n > 0) { off += (size_t)n; continue; }
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) {
            struct pollfd pfd = { .fd = fd, .events = POLLOUT };
            poll(&pfd, 1, 100);
            continue;
        }
        return -1;
    }
    return 0;
}

int h_terminal_ws(http_req *req, http_res *res)
{
    if (http_ws_upgrade(req, res)) {
        http_send_error(req, res, 400, "WebSocket upgrade failed");
        return 0;
    }

    int master = -1;
    pid_t child = -1;
    if (pty_spawn(&master, &child)) {
        http_ws_send(req->fd, 1, "Unable to start shell\r\n", 23);
        close(req->fd);
        return 2;
    }

    char buf[4096];
    for (;;) {
        struct pollfd fds[2] = {
            { .fd = req->fd, .events = POLLIN },
            { .fd = master, .events = POLLIN },
        };
        int pr = poll(fds, 2, 1000);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (fds[1].revents & POLLIN) {
            ssize_t n = read(master, buf, sizeof(buf));
            if (n > 0) {
                if (http_ws_send(req->fd, 2, buf, (size_t)n)) break;
            } else if (n == 0) {
                break;
            } else if (errno != EAGAIN && errno != EINTR) {
                break;
            }
        }
        if (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) {
            int op = 0;
            char *data = NULL;
            size_t len = 0;
            if (http_ws_recv(req->fd, &op, &data, &len)) break;
            if (op == 8) { free(data); break; } /* close */
            if (op == 9) { http_ws_send(req->fd, 10, data, len); free(data); continue; } /* ping */
            if (op == 1) { /* text frame: resize control */
                jval *v = json_parse(data, len);
                if (v && str_eq(json_gets(v, "type", ""), "resize")) {
                    int cols = (int)json_geti(v, "cols", 0);
                    int rows = (int)json_geti(v, "rows", 0);
                    if (cols > 0 && rows > 0) {
                        struct winsize ws = { .ws_row = (unsigned short)rows,
                                              .ws_col = (unsigned short)cols };
                        ioctl(master, TIOCSWINSZ, &ws);
                    }
                }
                json_free(v);
            } else if (op == 2 && len) {
                if (pty_write_all(master, data, len)) { free(data); break; }
            }
            free(data);
        }
        if (fds[0].revents & (POLLHUP | POLLNVAL)) break;
    }

    if (child > 0) {
        kill(-child, SIGHUP);
        int st;
        if (waitpid(child, &st, WNOHANG) == 0) {
            kill(-child, SIGKILL);
            waitpid(child, &st, 0);
        }
    }
    close(master);
    return 2;
}
