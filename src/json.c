/* json.c - minimal JSON parser/builder
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "json.h"
#include "common.h"

#include <ctype.h>
#include <math.h>

typedef struct {
    const char *s;
    size_t n, i;
    int depth;
} jparser;

static void jskip(jparser *p)
{
    while (p->i < p->n && isspace((unsigned char)p->s[p->i])) p->i++;
}

static jval *jparse_value(jparser *p);
static void jfree_str(jval *v);

static jval *jnew(jtype t)
{
    jval *v = xcalloc(1, sizeof(*v));
    v->t = t;
    return v;
}

void json_free(jval *v)
{
    if (!v) return;
    switch (v->t) {
    case JSTR: free(v->u.s); break;
    case JARR:
        for (size_t i = 0; i < v->u.a.n; i++) json_free(v->u.a.v[i]);
        free(v->u.a.v);
        break;
    case JOBJ:
        for (size_t i = 0; i < v->u.o.n; i++) {
            free(v->u.o.k[i]);
            json_free(v->u.o.v[i]);
        }
        free(v->u.o.k);
        free(v->u.o.v);
        break;
    default: break;
    }
    free(v);
}

static void jfree_str(jval *v) { (void)v; }

static int jhex(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static char *jparse_string(jparser *p)
{
    buf_t b; buf_init(&b);
    p->i++; /* opening quote */
    while (p->i < p->n) {
        unsigned char c = (unsigned char)p->s[p->i++];
        if (c == '"') break;
        if (c == '\\') {
            if (p->i >= p->n) break;
            char e = p->s[p->i++];
            switch (e) {
            case '"': buf_addc(&b, '"'); break;
            case '\\': buf_addc(&b, '\\'); break;
            case '/': buf_addc(&b, '/'); break;
            case 'b': buf_addc(&b, '\b'); break;
            case 'f': buf_addc(&b, '\f'); break;
            case 'n': buf_addc(&b, '\n'); break;
            case 'r': buf_addc(&b, '\r'); break;
            case 't': buf_addc(&b, '\t'); break;
            case 'u': {
                unsigned cp = 0;
                for (int k = 0; k < 4 && p->i < p->n; k++) {
                    int h = jhex((unsigned char)p->s[p->i++]);
                    if (h < 0) { h = 0; }
                    cp = cp * 16 + (unsigned)h;
                }
                if (cp >= 0xD800 && cp <= 0xDBFF && p->i + 6 < p->n &&
                    p->s[p->i] == '\\' && p->s[p->i+1] == 'u') {
                    p->i += 2;
                    unsigned lo = 0;
                    for (int k = 0; k < 4 && p->i < p->n; k++) {
                        int h = jhex((unsigned char)p->s[p->i++]);
                        if (h < 0) h = 0;
                        lo = lo * 16 + (unsigned)h;
                    }
                    if (lo >= 0xDC00 && lo <= 0xDFFF)
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                if (cp < 0x80) buf_addc(&b, (char)cp);
                else if (cp < 0x800) {
                    buf_addc(&b, (char)(0xC0 | (cp >> 6)));
                    buf_addc(&b, (char)(0x80 | (cp & 0x3F)));
                } else if (cp < 0x10000) {
                    buf_addc(&b, (char)(0xE0 | (cp >> 12)));
                    buf_addc(&b, (char)(0x80 | ((cp >> 6) & 0x3F)));
                    buf_addc(&b, (char)(0x80 | (cp & 0x3F)));
                } else {
                    buf_addc(&b, (char)(0xF0 | (cp >> 18)));
                    buf_addc(&b, (char)(0x80 | ((cp >> 12) & 0x3F)));
                    buf_addc(&b, (char)(0x80 | ((cp >> 6) & 0x3F)));
                    buf_addc(&b, (char)(0x80 | (cp & 0x3F)));
                }
                break;
            }
            default: buf_addc(&b, e);
            }
        } else {
            buf_addc(&b, (char)c);
        }
    }
    return buf_steal(&b);
}

static jval *jparse_value(jparser *p)
{
    jskip(p);
    if (p->i >= p->n) return NULL;
    if (++p->depth > 64) return NULL;
    char c = p->s[p->i];
    jval *v = NULL;
    if (c == '{') {
        p->i++;
        v = json_obj();
        for (;;) {
            jskip(p);
            if (p->i >= p->n) break;
            if (p->s[p->i] == '}') { p->i++; break; }
            if (p->s[p->i] != '"') break;
            char *k = jparse_string(p);
            jskip(p);
            if (p->i >= p->n || p->s[p->i] != ':') { free(k); break; }
            p->i++;
            jval *vv = jparse_value(p);
            if (!vv) { free(k); break; }
            json_obj_set(v, k, vv);
            free(k);
            jskip(p);
            if (p->i < p->n && p->s[p->i] == ',') { p->i++; continue; }
            if (p->i < p->n && p->s[p->i] == '}') { p->i++; break; }
            break;
        }
    } else if (c == '[') {
        p->i++;
        v = json_arr();
        for (;;) {
            jskip(p);
            if (p->i >= p->n) break;
            if (p->s[p->i] == ']') { p->i++; break; }
            jval *vv = jparse_value(p);
            if (!vv) break;
            json_arr_add(v, vv);
            jskip(p);
            if (p->i < p->n && p->s[p->i] == ',') { p->i++; continue; }
            if (p->i < p->n && p->s[p->i] == ']') { p->i++; break; }
            break;
        }
    } else if (c == '"') {
        v = jnew(JSTR);
        v->u.s = jparse_string(p);
    } else if (!strncmp(p->s + p->i, "true", 4)) {
        p->i += 4; v = json_bool(1);
    } else if (!strncmp(p->s + p->i, "false", 5)) {
        p->i += 5; v = json_bool(0);
    } else if (!strncmp(p->s + p->i, "null", 4)) {
        p->i += 4; v = json_null();
    } else {
        size_t st = p->i;
        while (p->i < p->n && (isdigit((unsigned char)p->s[p->i]) ||
               p->s[p->i] == '-' || p->s[p->i] == '+' || p->s[p->i] == '.' ||
               p->s[p->i] == 'e' || p->s[p->i] == 'E'))
            p->i++;
        if (p->i == st) return NULL;
        char tmp[64];
        size_t l = p->i - st < 63 ? p->i - st : 63;
        memcpy(tmp, p->s + st, l); tmp[l] = 0;
        v = json_num(strtod(tmp, NULL));
    }
    p->depth--;
    return v;
}

jval *json_parse(const char *s, size_t n)
{
    jparser p = { s, n, 0, 0 };
    jval *v = jparse_value(&p);
    return v;
}
jval *json_parse_str(const char *s) { return json_parse(s, strlen(s ? s : "")); }

jval *json_null(void) { return jnew(JNULL); }
jval *json_bool(int b) { jval *v = jnew(JBOOL); v->u.b = !!b; return v; }
jval *json_num(double n) { jval *v = jnew(JNUM); v->u.n = n; return v; }
jval *json_int(long long n) { return json_num((double)n); }
jval *json_str(const char *s) { jval *v = jnew(JSTR); v->u.s = xstrdup(s ? s : ""); return v; }
jval *json_arr(void) { return jnew(JARR); }
jval *json_obj(void) { return jnew(JOBJ); }

void json_arr_add(jval *a, jval *v)
{
    if (!a || a->t != JARR || !v) return;
    if (a->u.a.n == a->u.a.cap) {
        a->u.a.cap = a->u.a.cap ? a->u.a.cap * 2 : 8;
        a->u.a.v = xrealloc(a->u.a.v, sizeof(jval *) * a->u.a.cap);
    }
    a->u.a.v[a->u.a.n++] = v;
}

void json_obj_set(jval *o, const char *k, jval *v)
{
    if (!o || o->t != JOBJ || !v) return;
    for (size_t i = 0; i < o->u.o.n; i++) {
        if (str_eq(o->u.o.k[i], k)) {
            json_free(o->u.o.v[i]);
            o->u.o.v[i] = v;
            return;
        }
    }
    if (o->u.o.n == o->u.o.cap) {
        o->u.o.cap = o->u.o.cap ? o->u.o.cap * 2 : 8;
        o->u.o.k = xrealloc(o->u.o.k, sizeof(char *) * o->u.o.cap);
        o->u.o.v = xrealloc(o->u.o.v, sizeof(jval *) * o->u.o.cap);
    }
    o->u.o.k[o->u.o.n] = xstrdup(k);
    o->u.o.v[o->u.o.n] = v;
    o->u.o.n++;
}

void json_obj_setstr(jval *o, const char *k, const char *v) { json_obj_set(o, k, json_str(v)); }
void json_obj_setint(jval *o, const char *k, long long v) { json_obj_set(o, k, json_int(v)); }
void json_obj_setbool(jval *o, const char *k, int v) { json_obj_set(o, k, json_bool(v)); }

jval *json_get(jval *v, const char *k)
{
    if (!v) return NULL;
    if (v->t == JOBJ) {
        for (size_t i = 0; i < v->u.o.n; i++)
            if (str_eq(v->u.o.k[i], k)) return v->u.o.v[i];
        return NULL;
    }
    if (v->t == JARR) {
        char *end = NULL;
        long idx = strtol(k, &end, 10);
        if (end && !*end && idx >= 0 && (size_t)idx < v->u.a.n)
            return v->u.a.v[idx];
    }
    return NULL;
}

const char *json_gets(jval *v, const char *k, const char *def)
{
    jval *x = json_get(v, k);
    if (!x) return def;
    if (x->t == JSTR) return x->u.s;
    if (x->t == JNUM) { static char tmp[64]; snprintf(tmp, sizeof tmp, "%g", x->u.n); return tmp; }
    if (x->t == JBOOL) return x->u.b ? "true" : "false";
    return def;
}
long long json_geti(jval *v, const char *k, long long def)
{
    jval *x = json_get(v, k);
    if (!x) return def;
    if (x->t == JNUM) return (long long)x->u.n;
    if (x->t == JSTR) return atoll(x->u.s);
    if (x->t == JBOOL) return x->u.b;
    return def;
}
double json_getn(jval *v, const char *k, double def)
{
    jval *x = json_get(v, k);
    if (!x) return def;
    if (x->t == JNUM) return x->u.n;
    if (x->t == JSTR) return atof(x->u.s);
    return def;
}
int json_getb(jval *v, const char *k, int def)
{
    jval *x = json_get(v, k);
    if (!x) return def;
    if (x->t == JBOOL) return x->u.b;
    if (x->t == JNUM) return x->u.n != 0;
    if (x->t == JSTR) return str_ieq(x->u.s, "true") || str_eq(x->u.s, "1") ||
                              str_ieq(x->u.s, "on") || str_ieq(x->u.s, "yes");
    return def;
}
size_t json_len(jval *v)
{
    if (!v) return 0;
    if (v->t == JARR) return v->u.a.n;
    if (v->t == JOBJ) return v->u.o.n;
    return 0;
}

static void jemit_str(buf_t *b, const char *s)
{
    buf_addc(b, '"');
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
        switch (*p) {
        case '"': buf_adds(b, "\\\""); break;
        case '\\': buf_adds(b, "\\\\"); break;
        case '\n': buf_adds(b, "\\n"); break;
        case '\r': buf_adds(b, "\\r"); break;
        case '\t': buf_adds(b, "\\t"); break;
        case '\b': buf_adds(b, "\\b"); break;
        case '\f': buf_adds(b, "\\f"); break;
        default:
            if (*p < 0x20) buf_printf(b, "\\u%04x", *p);
            else buf_addc(b, (char)*p);
        }
    }
    buf_addc(b, '"');
}

static void jemit(buf_t *b, jval *v)
{
    if (!v) { buf_adds(b, "null"); return; }
    switch (v->t) {
    case JNULL: buf_adds(b, "null"); break;
    case JBOOL: buf_adds(b, v->u.b ? "true" : "false"); break;
    case JNUM: {
        double n = v->u.n;
        if (!isfinite(n)) { buf_adds(b, "0"); break; }
        if (n == (double)(long long)n && fabs(n) < 1e15)
            buf_printf(b, "%lld", (long long)n);
        else
            buf_printf(b, "%.10g", n);
        break;
    }
    case JSTR: jemit_str(b, v->u.s); break;
    case JARR:
        buf_addc(b, '[');
        for (size_t i = 0; i < v->u.a.n; i++) {
            if (i) buf_addc(b, ',');
            jemit(b, v->u.a.v[i]);
        }
        buf_addc(b, ']');
        break;
    case JOBJ:
        buf_addc(b, '{');
        for (size_t i = 0; i < v->u.o.n; i++) {
            if (i) buf_addc(b, ',');
            jemit_str(b, v->u.o.k[i]);
            buf_addc(b, ':');
            jemit(b, v->u.o.v[i]);
        }
        buf_addc(b, '}');
        break;
    }
}

char *json_dump(jval *v)
{
    buf_t b; buf_init(&b);
    jemit(&b, v);
    return buf_steal(&b);
}

void json_dump_buf(jval *v, void (*emit)(void *, const char *, size_t), void *ctx)
{
    buf_t b; buf_init(&b);
    jemit(&b, v);
    emit(ctx, b.data, b.len);
    buf_free(&b);
}
