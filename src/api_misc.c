/* api_misc.c - notifications and campaigns
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "app.h"

#include <dirent.h>
#include <sys/stat.h>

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
        int displayed = (req->nparams > 1 && !strcmp(req->params[1], "displayed")) ||
                        str_endswith(req->path, "/displayed");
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

