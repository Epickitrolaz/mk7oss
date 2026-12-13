/* api_misc.c - modules, packages, notifications, campaigns
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "app.h"

#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>

/* ---------------- modules ---------------- */
static const char *modules_dir(void)
{
    return rooted("/pineapple/ui/modules");
}

static jval *module_json(const char *dir, const char *name)
{
    char *mp = path_join(dir, "module.json");
    size_t len = 0;
    char *data = read_file(mp, &len);
    free(mp);
    jval *o = data ? json_parse_str(data) : json_obj();
    free(data);
    if (!o) o = json_obj();
    if (!json_get(o, "name")) json_obj_setstr(o, "name", name);
    if (!json_get(o, "description")) json_obj_setstr(o, "description", "");
    if (!json_get(o, "author")) json_obj_setstr(o, "author", "");
    if (!json_get(o, "version")) json_obj_setstr(o, "version", "");
    json_obj_setstr(o, "moduleName", name);
    char *fav = xasprintf("/etc/pineapple/mk7oss/fav_%s", name);
    json_obj_setbool(o, "favourite", file_exists(rooted(fav)));
    json_obj_setbool(o, "registered", 1);
    json_obj_setbool(o, "missing", 0);
    json_obj_setbool(o, "hasIcon", 1);
    free(fav);
    return o;
}

static int is_module_dir(const char *path)
{
    char *m = path_join(path, "module.json");
    char *p = path_join(path, "module.py");
    int ok = file_exists(m) || file_exists(p);
    free(m); free(p);
    return ok;
}

int h_modules(http_req *req, http_res *res)
{
    const char *dir = modules_dir();
    DIR *d = opendir(dir);
    jval *arr = json_arr();
    if (d) {
        struct dirent *de;
        while ((de = readdir(d))) {
            if (de->d_name[0] == '.' || !strcmp(de->d_name, "README")) continue;
            char *sub = path_join(dir, de->d_name);
            if (dir_exists(sub) && is_module_dir(sub))
                json_arr_add(arr, module_json(sub, de->d_name));
            free(sub);
        }
        closedir(d);
    }
    if (json_len(arr) == 0) { json_free(arr); http_send_json(req, res, 200, json_null()); return 0; }
    http_send_json(req, res, 200, arr);
    return 0;
}

int h_modules_available(http_req *req, http_res *res)
{
    http_send_json(req, res, 400, json_err_obj("Device is not online"));
    return 0;
}

int h_module_install(http_req *req, http_res *res)
{
    http_send_json(req, res, 400, json_err_obj("Device is not online"));
    return 0;
}

int h_module_sideload(http_req *req, http_res *res)
{
    const char *data = NULL;
    size_t len = 0;
    char *filename = NULL;
    const char *ct = http_header_get(req, "Content-Type");
    if (ct && strstr(ct, "multipart/form-data")) {
        if (http_multipart_get(req, "module", &data, &len, &filename) &&
            http_multipart_get(req, "tar", &data, &len, &filename)) {
            http_send_json(req, res, 400, json_err_obj("No module archive"));
            return 0;
        }
    } else {
        data = req->body; len = req->body_len;
    }
    if (!len) { free(filename); http_send_json(req, res, 400, json_err_obj("Empty archive")); return 0; }
    char *tmp = xstrdup(rooted("/tmp/module.tar.gz"));
    write_file(tmp, data, len);
    char *out = NULL;
    char *cmd = xasprintf("tar -xzf %s -C %s 2>&1", tmp, modules_dir());
    run_shell(cmd, &out, NULL, 60000);
    free(cmd);
    free(tmp);
    free(filename);
    if (out && *out && strstr(out, "Error")) {
        jval *o = json_err_obj(out);
        free(out);
        http_send_json(req, res, 400, o);
        return 0;
    }
    free(out);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_module_favourite(http_req *req, http_res *res)
{
    const char *name = req->nparams ? req->params[0] : "";
    jval *body = json_parse(req->body, req->body_len);
    int fav = body ? json_getb(body, "favourite", json_getb(body, "favorite", 1)) : 1;
    char *path = xasprintf("/etc/pineapple/mk7oss/fav_%s", name);
    if (fav) write_file(rooted(path), "", 0);
    else unlink(rooted(path));
    free(path);
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_module_delete(http_req *req, http_res *res)
{
    const char *name = req->nparams ? req->params[0] : "";
    if (!name || !*name || strstr(name, "..")) {
        http_send_json(req, res, 400, json_err_obj("Invalid module"));
        return 0;
    }
    char *dir = xasprintf("%s/%s", modules_dir(), name);
    rmrf(dir);
    free(dir);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

/* ---------------- packages ---------------- */
int h_packages(http_req *req, http_res *res)
{
    const char *what = strstr(req->path, "installed") ? "list-installed" : "list-available";
    char *out = NULL;
    if (!is_mock()) {
        char *cmd = xasprintf("/usr/libexec/opkg/opkg-call %s 2>/dev/null", what);
        run_shell(cmd, &out, NULL, 60000);
        free(cmd);
    }
    if (!out || !*out) {
        if (strstr(req->path, "available")) {
            free(out);
            http_send_json(req, res, 400, json_err_obj("Device is not online"));
            return 0;
        }
    }
    jval *arr = json_arr();
    if (out) {
        char **lines = NULL;
        int n = str_split(out, '\n', &lines, 0);
        for (int i = 0; i < n; i++) {
            char *l = str_trim(lines[i]);
            if (!*l) continue;
            char *sp = strchr(l, ' ');
            jval *o = json_obj();
            if (sp) {
                *sp = 0;
                json_obj_setstr(o, "name", l);
                json_obj_setstr(o, "version", str_trim(sp + 1));
            } else {
                json_obj_setstr(o, "name", l);
                json_obj_setstr(o, "version", "");
            }
            json_arr_add(arr, o);
        }
        str_freev(lines, n);
    }
    free(out);
    http_send_json(req, res, 200, arr);
    return 0;
}

int h_packages_install(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    const char *name = body ? json_gets(body, "name", NULL) : NULL;
    if (!name) {
        json_free(body);
        http_send_json(req, res, 400, json_err_obj("No package specified"));
        return 0;
    }
    if (fork() == 0) {
        char *cmd = xasprintf("opkg install '%s' >/tmp/opkg.log 2>&1", name);
        run_shell_quiet(cmd);
        free(cmd);
        _exit(0);
    }
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_packages_remove(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    const char *name = body ? json_gets(body, "name", NULL) : NULL;
    if (name) {
        char *cmd = xasprintf("opkg remove '%s' >/tmp/opkg.log 2>&1", name);
        run_q("%s", cmd);
        free(cmd);
    }
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

/* ---------------- notifications ---------------- */
static jval *notification_json(const notification *n)
{
    jval *o = json_obj();
    json_obj_setint(o, "id", n->id);
    json_obj_setstr(o, "message", n->message);
    json_obj_setint(o, "level", n->level);
    json_obj_setstr(o, "module_name", n->module);
    json_obj_setstr(o, "module", n->module);
    json_obj_setbool(o, "displayed", n->displayed);
    json_obj_setbool(o, "read", n->read);
    json_obj_setint(o, "timestamp", n->ts);
    return o;
}

int h_notifications(http_req *req, http_res *res)
{
    if (!strcmp(req->method, "GET")) {
        notification items[128];
        int n = store_notif_list(items, 128);
        jval *arr = json_arr();
        for (int i = 0; i < n; i++) json_arr_add(arr, notification_json(&items[i]));
        http_send_json(req, res, 200, arr);
        return 0;
    }
    if (!strcmp(req->method, "PUT")) {
        notification items[256];
        int n = store_notif_list(items, 256);
        for (int i = 0; i < n; i++) store_notif_mark(items[i].id, 2, 1);
        http_send_json(req, res, 200, json_ok());
        return 0;
    }
    if (!strcmp(req->method, "DELETE")) {
        store_notif_clear();
        http_send_json(req, res, 200, json_ok());
        return 0;
    }
    http_send_json(req, res, 405, json_err_obj("method is not allowed"));
    return 0;
}

int h_notification_item(http_req *req, http_res *res)
{
    int id = atoi(req->params[0]);
    if (!strcmp(req->method, "DELETE")) {
        store_notif_delete(id);
        http_send_json(req, res, 200, json_ok());
        return 0;
    }
    if (!strcmp(req->method, "PUT")) {
        int displayed = req->nparams > 1 && !strcmp(req->params[1], "displayed");
        store_notif_mark(id, displayed ? 1 : 2, 1);
        http_send_json(req, res, 200, json_ok());
        return 0;
    }
    http_send_json(req, res, 200, json_ok());
    return 0;
}

/* ---------------- campaigns ---------------- */
int h_campaigns(http_req *req, http_res *res)
{
    const char *dir = rooted("/etc/pineapple/campaigns");
    DIR *d = opendir(dir);
    jval *arr = json_arr();
    if (d) {
        struct dirent *de;
        while ((de = readdir(d))) {
            if (de->d_name[0] == '.') continue;
            char *sub = path_join(dir, de->d_name);
            if (!dir_exists(sub)) { free(sub); continue; }
            jval *o = json_obj();
            json_obj_setstr(o, "name", de->d_name);
            char *en = path_join(sub, "enabled");
            json_obj_setbool(o, "enabled", file_exists(en));
            free(en);
            char *cfg = path_join(sub, "config.json");
            size_t len = 0;
            char *data = read_file(cfg, &len);
            if (data) {
                jval *c = json_parse_str(data);
                if (c && c->t == JOBJ) {
                    for (size_t i = 0; i < c->u.o.n; i++)
                        json_obj_set(o, c->u.o.k[i], json_parse_str(json_dump(c->u.o.v[i])));
                }
                json_free(c);
            }
            free(data);
            free(cfg);
            free(sub);
            json_arr_add(arr, o);
        }
        closedir(d);
    }
    jval *o = json_obj();
    json_obj_set(o, "campaigns", json_len(arr) ? arr : json_null());
    http_send_json(req, res, 200, o);
    return 0;
}

int h_campaign_create(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    const char *name = json_gets(body, "name", NULL);
    if (!name || !*name || strstr(name, "..") || strchr(name, '/')) {
        json_free(body);
        http_send_json(req, res, 400, json_err_obj("Invalid campaign name"));
        return 0;
    }
    char *dir = xasprintf("/etc/pineapple/campaigns/%s", name);
    if (dir_exists(rooted(dir))) {
        free(dir); json_free(body);
        http_send_json(req, res, 400, json_err_obj("campaign already exists"));
        return 0;
    }
    mkdir_p(rooted(dir), 0755);
    char *cfg = path_join(rooted(dir), "config.json");
    char *s = json_dump(body);
    write_file(cfg, s, strlen(s));
    free(cfg); free(s); free(dir);
    json_free(body);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_campaign_item(http_req *req, http_res *res)
{
    const char *name = req->nparams ? req->params[0] : "";
    if (!name || !*name || strstr(name, "..")) {
        http_send_json(req, res, 400, json_err_obj("Invalid campaign"));
        return 0;
    }
    char *dir = xasprintf("/etc/pineapple/campaigns/%s", name);
    if (!dir_exists(rooted(dir))) {
        free(dir);
        http_send_json(req, res, 404, json_err_obj("Campaign not found"));
        return 0;
    }
    const char *sub = req->nparams > 1 ? req->params[1] : "";
    if (str_endswith(req->path, "/enable")) sub = "enable";
    else if (str_endswith(req->path, "/disable")) sub = "disable";
    if (!strcmp(sub, "enable")) {
        char *f = path_join(rooted(dir), "enabled");
        write_file(f, "", 0);
        free(f);
    } else if (!strcmp(sub, "disable")) {
        char *f = path_join(rooted(dir), "enabled");
        unlink(f);
        free(f);
    } else if (!strcmp(req->method, "DELETE")) {
        rmrf(rooted(dir));
    }
    free(dir);
    http_send_json(req, res, 200, json_ok());
    return 0;
}

int h_campaign_reports(http_req *req, http_res *res)
{
    if (!strcmp(req->method, "DELETE")) {
        char *dir = xstrdup(rooted("/etc/pineapple/campaigns/reports"));
        rmrf(dir);
        mkdir_p(dir, 0755);
        free(dir);
        http_send_json(req, res, 200, json_ok());
        return 0;
    }
    const char *dir = rooted("/etc/pineapple/campaigns/reports");
    DIR *d = opendir(dir);
    jval *arr = json_arr();
    if (d) {
        struct dirent *de;
        while ((de = readdir(d))) {
            if (de->d_name[0] == '.') continue;
            jval *o = json_obj();
            json_obj_setstr(o, "name", de->d_name);
            char *full = path_join(dir, de->d_name);
            json_obj_setint(o, "size", file_size(full));
            free(full);
            json_arr_add(arr, o);
        }
        closedir(d);
    }
    http_send_json(req, res, 200, arr);
    return 0;
}

/* ---------------- module runtime ---------------- */
static int module_socket_path(const char *name, char *out, size_t n)
{
    if (!name || !*name || strchr(name, '/') || strstr(name, "..")) return -1;
    snprintf(out, n, "/tmp/modules/%s.sock", name);
    return 0;
}

static int module_process_exists(const char *name);

static int module_spawn(const char *name)
{
    if (module_process_exists(name)) return 0;
    mkdir_p(rooted("/tmp/modules"), 0755);
    char *dir = xasprintf("%s/%s", modules_dir(), name);
    char *script = path_join(dir, "module.py");
    if (!file_exists(script)) {
        free(script); free(dir);
        return -1;
    }
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        /* do not leak the HTTP listener or client sockets into modules */
        for (int fd = 3; fd < 1024; fd++) close(fd);
        if (chdir(dir)) _exit(1);
        char *log = xasprintf("/tmp/module-%s.log", name);
        int fd = open(log, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) { dup2(fd, 1); dup2(fd, 2); close(fd); }
        setenv("PYTHONPATH", "/usr/lib/pineapple", 1);
        execl("/usr/bin/python3", "python3", "module.py", (char *)NULL);
        _exit(127);
    }
    free(script);
    free(dir);
    return pid > 0 ? 0 : -1;
}

static int module_connect_retry(const char *name, int ms)
{
    char path[PATH_MAX];
    if (module_socket_path(name, path, sizeof(path))) return -1;
    size_t path_len = strlen(path);
    if (path_len >= sizeof(((struct sockaddr_un *)0)->sun_path)) return -1;
    for (int waited = 0; waited <= ms; waited += 100) {
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd >= 0) {
            struct sockaddr_un sa;
            memset(&sa, 0, sizeof(sa));
            sa.sun_family = AF_UNIX;
            memcpy(sa.sun_path, path, path_len + 1);
            if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) == 0)
                return fd;
            close(fd);
        }
        if (waited < ms) usleep(100 * 1000);
    }
    return -1;
}

int h_module_request(http_req *req, http_res *res)
{
    jval *body = json_parse(req->body, req->body_len);
    if (!body) { http_send_error(req, res, 400, "Invalid JSON"); return 0; }
    const char *module = json_gets(body, "module", NULL);
    if (!module || !*module) {
        json_free(body);
        http_send_json(req, res, 400, json_err_obj("No module specified"));
        return 0;
    }
    /* give a module started at boot time a moment to bind its socket */
    int fd = module_connect_retry(module, 20000);
    if (fd < 0 && !module_process_exists(module)) {
        module_spawn(module);
        fd = module_connect_retry(module, 20000);
    }
    if (fd < 0) {
        json_free(body);
        http_send_json(req, res, 500, json_err_obj("Module is not running"));
        return 0;
    }
    char *payload = json_dump(body);
    json_free(body);
    size_t plen = strlen(payload);
    size_t wrote = 0;
    while (wrote < plen) {
        ssize_t n = write(fd, payload + wrote, plen - wrote);
        if (n <= 0) break;
        wrote += (size_t)n;
    }
    free(payload);
    close(fd);
    /* The Hak5 module SDK accepts the request on one connection and publishes
       the response by accepting a second one. */
    fd = module_connect_retry(module, 5000);
    if (fd < 0) {
        http_send_json(req, res, 500, json_err_obj("Module returned no response"));
        return 0;
    }
    buf_t out; buf_init(&out);
    struct timeval tv = {30, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char chunk[8192];
    ssize_t n;
    while ((n = read(fd, chunk, sizeof(chunk))) > 0) buf_add(&out, chunk, (size_t)n);
    close(fd);
    if (!out.len) {
        buf_free(&out);
        http_send_json(req, res, 500, json_err_obj("Module returned no response"));
        return 0;
    }
    jval *v = json_parse(out.data, out.len);
    buf_free(&out);
    if (!v) {
        http_send_json(req, res, 500, json_err_obj("Module returned invalid JSON"));
        return 0;
    }
    http_send_json(req, res, 200, v);
    return 0;
}

static int module_process_exists(const char *name)
{
    char want[PATH_MAX];
    snprintf(want, sizeof(want), "%s/%s", modules_dir(), name);
    DIR *d = opendir("/proc");
    if (!d) return 0;
    int found = 0;
    struct dirent *de;
    while ((de = readdir(d)) && !found) {
        int pid = atoi(de->d_name);
        if (pid <= 1) continue;
        char path[64], buf[512];
        snprintf(path, sizeof(path), "/proc/%d/cmdline", pid);
        int fd = open(path, O_RDONLY);
        if (fd < 0) continue;
        ssize_t n = read(fd, buf, sizeof(buf) - 1);
        close(fd);
        if (n <= 0) continue;
        buf[n] = 0;
        for (ssize_t i = 0; i < n - 1; i++) if (buf[i] == 0) buf[i] = ' ';
        if (!strstr(buf, "module.py")) continue;
        snprintf(path, sizeof(path), "/proc/%d/cwd", pid);
        ssize_t l = readlink(path, buf, sizeof(buf) - 1);
        if (l <= 0) continue;
        buf[l] = 0;
        if (str_eq(buf, want)) found = 1;
    }
    closedir(d);
    return found;
}

static int module_pid_matches(pid_t pid)
{
    char path[64], buf[512];
    snprintf(path, sizeof(path), "/proc/%d/cmdline", (int)pid);
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return 0;
    buf[n] = 0;
    for (ssize_t i = 0; i < n - 1; i++) if (buf[i] == 0) buf[i] = ' ';
    if (!strstr(buf, "module.py")) return 0;
    snprintf(path, sizeof(path), "/proc/%d/cwd", (int)pid);
    ssize_t l = readlink(path, buf, sizeof(buf) - 1);
    if (l <= 0) return 0;
    buf[l] = 0;
    return str_startswith(buf, modules_dir());
}

void modules_stop_all(void)
{
    DIR *d = opendir("/proc");
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d))) {
        int pid = atoi(de->d_name);
        if (pid > 1 && module_pid_matches(pid)) kill(pid, SIGTERM);
    }
    closedir(d);
    usleep(300 * 1000);
    d = opendir("/proc");
    if (!d) return;
    while ((de = readdir(d))) {
        int pid = atoi(de->d_name);
        if (pid > 1 && module_pid_matches(pid)) kill(pid, SIGKILL);
    }
    closedir(d);
}

void modules_start_all(void)
{
    mkdir_p(rooted("/tmp/modules"), 0755);
    modules_stop_all();
    DIR *md = opendir(rooted("/tmp/modules"));
    if (md) {
        struct dirent *me;
        while ((me = readdir(md))) {
            if (me->d_name[0] == '.') continue;
            if (str_endswith(me->d_name, ".sock") || str_endswith(me->d_name, ".pid")) {
                char *p = xasprintf("/tmp/modules/%s", me->d_name);
                unlink(rooted(p));
                free(p);
            }
        }
        closedir(md);
    }
    const char *dir = modules_dir();
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (de->d_name[0] == '.') continue;
        char *script = xasprintf("%s/%s/module.py", dir, de->d_name);
        if (file_exists(script)) {
            LOGI("starting module %s", de->d_name);
            module_spawn(de->d_name);
        }
        free(script);
    }
    closedir(d);
}
