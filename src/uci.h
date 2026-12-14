/* uci.h - tiny UCI config reader/writer
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef MK7_UCI_H
#define MK7_UCI_H

#include "json.h"

typedef struct uci_section uci_section;
typedef struct uci_package uci_package;

struct uci_section {
    char *type;
    char *name;      /* may be NULL for anonymous sections */
    char **optk;
    char **optv;
    size_t nopt, capopt;
    int anonymous;
    uci_section *next;
};

struct uci_package {
    char *name;
    uci_section *sections;
    int dirty;
};

uci_package *uci_load(const char *name);
void uci_save(uci_package *p);
void uci_free(uci_package *p);

uci_section *uci_find(uci_package *p, const char *sect);
uci_section *uci_add(uci_package *p, const char *type, const char *name);
void uci_del(uci_package *p, uci_section *s);

const char *uci_get(uci_package *p, const char *sect, const char *opt);
const char *uci_sec_get(uci_section *s, const char *opt);
void uci_sec_set(uci_section *s, const char *opt, const char *val);
void uci_sec_setb(uci_section *s, const char *opt, int val);
void uci_sec_seti(uci_section *s, const char *opt, long val);
int uci_getb(uci_package *p, const char *sect, const char *opt, int def);
long uci_geti(uci_package *p, const char *sect, const char *opt, long def);
void uci_set(uci_package *p, const char *sect, const char *opt, const char *val);
void uci_setb(uci_package *p, const char *sect, const char *opt, int val);
void uci_seti(uci_package *p, const char *sect, const char *opt, long val);
void uci_unset(uci_package *p, const char *sect, const char *opt);
int uci_count(uci_package *p, const char *type);
uci_section *uci_nth(uci_package *p, const char *type, int idx);

/* Convenience: read one value from /etc/config/<conf>. */
char *uci_get_conf(const char *conf, const char *sect, const char *opt);
int uci_set_conf(const char *conf, const char *sect, const char *opt, const char *val);
int uci_commit_conf(const char *conf);

#endif
