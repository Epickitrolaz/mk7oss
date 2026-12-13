/* api_misc.c - modules, packages, notifications, campaigns
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "app.h"

#include <dirent.h>
#include <sys/stat.h>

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
