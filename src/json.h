/* json.h - minimal JSON parser/builder
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef MK7_JSON_H
#define MK7_JSON_H

#include <stddef.h>

typedef enum { JNULL, JBOOL, JNUM, JSTR, JARR, JOBJ } jtype;

typedef struct jval jval;
struct jval {
    jtype t;
    union {
        int b;
        double n;
        char *s;
        struct { jval **v; size_t n, cap; } a;
        struct { char **k; jval **v; size_t n, cap; } o;
    } u;
};

jval *json_parse(const char *s, size_t n);
jval *json_parse_str(const char *s);
void  json_free(jval *v);

jval *json_null(void);
jval *json_bool(int b);
jval *json_num(double n);
jval *json_int(long long n);
jval *json_str(const char *s);
jval *json_arr(void);
jval *json_obj(void);
void  json_arr_add(jval *a, jval *v);
void  json_obj_set(jval *o, const char *k, jval *v);
void  json_obj_setstr(jval *o, const char *k, const char *v);
void  json_obj_setint(jval *o, const char *k, long long v);
void  json_obj_setbool(jval *o, const char *k, int v);

jval       *json_get(jval *v, const char *k);
const char *json_gets(jval *v, const char *k, const char *def);
long long   json_geti(jval *v, const char *k, long long def);
double      json_getn(jval *v, const char *k, double def);
int         json_getb(jval *v, const char *k, int def);
size_t      json_len(jval *v);

char *json_dump(jval *v);
void  json_dump_buf(jval *v, void (*emit)(void *, const char *, size_t), void *ctx);

#endif
