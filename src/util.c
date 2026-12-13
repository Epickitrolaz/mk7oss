/* util.c - buffers, strings, encoding, files, processes
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "common.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>

char g_root[PATH_MAX] = "";
int g_util_mock = 0;

void buf_init(buf_t *b) { b->data = NULL; b->len = b->cap = 0; }
void buf_free(buf_t *b) { free(b->data); buf_init(b); }

void buf_reserve(buf_t *b, size_t extra)
{
    if (b->len + extra + 1 <= b->cap) return;
    size_t cap = b->cap ? b->cap : 128;
    while (cap < b->len + extra + 1) cap *= 2;
    b->data = xrealloc(b->data, cap);
    b->cap = cap;
}

void buf_add(buf_t *b, const void *p, size_t n)
{
    if (!n) return;
    buf_reserve(b, n);
    memcpy(b->data + b->len, p, n);
    b->len += n;
    b->data[b->len] = 0;
}

void buf_adds(buf_t *b, const char *s) { if (s) buf_add(b, s, strlen(s)); }
void buf_addc(buf_t *b, char c) { buf_add(b, &c, 1); }

void buf_vprintf(buf_t *b, const char *fmt, va_list ap)
{
    va_list cp;
    va_copy(cp, ap);
    int n = vsnprintf(NULL, 0, fmt, cp);
    va_end(cp);
    if (n < 0) return;
    buf_reserve(b, (size_t)n);
    vsnprintf(b->data + b->len, (size_t)n + 1, fmt, ap);
    b->len += (size_t)n;
}

void buf_printf(buf_t *b, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    buf_vprintf(b, fmt, ap);
    va_end(ap);
}

char *buf_steal(buf_t *b)
{
    char *p = b->data ? b->data : xstrdup("");
    buf_init(b);
    return p;
}

void *xmalloc(size_t n)
{
    if (n > (1u << 30)) fprintf(stderr, "mk7d: huge malloc %zu from %p\n", n, __builtin_return_address(0));
    void *p = malloc(n ? n : 1);
    if (!p) { fprintf(stderr, "out of memory (malloc %zu from %p)\n", n, __builtin_return_address(0)); abort(); }
    return p;
}
void *xcalloc(size_t n, size_t sz)
{
    if (n && sz > (1u << 30) / (n ? n : 1)) fprintf(stderr, "mk7d: huge calloc %zu x %zu from %p\n", n, sz, __builtin_return_address(0));
    void *p = calloc(n ? n : 1, sz ? sz : 1);
    if (!p) { fprintf(stderr, "out of memory (calloc %zu x %zu from %p)\n", n, sz, __builtin_return_address(0)); abort(); }
    return p;
}
void *xrealloc(void *p, size_t n)
{
    if (n > (1u << 30)) fprintf(stderr, "mk7d: huge realloc %zu from %p\n", n, __builtin_return_address(0));
    void *q = realloc(p, n ? n : 1);
    if (!q) { fprintf(stderr, "out of memory (realloc %zu from %p)\n", n, __builtin_return_address(0)); abort(); }
    return q;
}
char *xstrdup(const char *s) { return s ? xstrndup(s, strlen(s)) : NULL; }
char *xstrndup(const char *s, size_t n)
{
    char *p = xmalloc(n + 1);
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}
char *xasprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) return xstrdup("");
    char *p = xmalloc((size_t)n + 1);
    va_start(ap, fmt);
    vsnprintf(p, (size_t)n + 1, fmt, ap);
    va_end(ap);
    return p;
}

int str_eq(const char *a, const char *b) { return a && b && !strcmp(a, b); }
int str_ieq(const char *a, const char *b)
{
    if (!a || !b) return 0;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++; b++;
    }
    return !*a && !*b;
}
int str_startswith(const char *s, const char *pfx)
{
    return s && pfx && !strncmp(s, pfx, strlen(pfx));
}
int str_endswith(const char *s, const char *sfx)
{
    size_t ls, lf;
    if (!s || !sfx) return 0;
    ls = strlen(s); lf = strlen(sfx);
    return ls >= lf && !strcmp(s + ls - lf, sfx);
}
char *str_trim(char *s)
{
    char *e;
    if (!s) return s;
    while (*s && isspace((unsigned char)*s)) s++;
    e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}
void str_to_lower(char *s) { for (; s && *s; s++) *s = (char)tolower((unsigned char)*s); }
char *str_join(const char *a, const char *b)
{
    size_t la = a ? strlen(a) : 0, lb = b ? strlen(b) : 0;
    char *p = xmalloc(la + lb + 1);
    if (la) memcpy(p, a, la);
    if (lb) memcpy(p + la, b, lb);
    p[la + lb] = 0;
    return p;
}
int str_split(const char *s, char sep, char ***out, int max)
{
    int n = 0, cap = 8;
    const char *p = s;
    char **v = xmalloc(sizeof(char *) * (size_t)cap);
    if (!s) { *out = v; return 0; }
    for (;;) {
        const char *e = strchr(p, sep);
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (max > 0 && n == max - 1) len = strlen(p);
        if (n == cap) { cap *= 2; v = xrealloc(v, sizeof(char *) * (size_t)cap); }
        v[n++] = xstrndup(p, len);
        if (!e || (max > 0 && n >= max)) break;
        p = e + 1;
    }
    *out = v;
    return n;
}
void str_freev(char **v, int n)
{
    if (!v) return;
    for (int i = 0; i < n; i++) free(v[i]);
    free(v);
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

char *url_decode(const char *s)
{
    size_t n = strlen(s ? s : "");
    char *o = xmalloc(n + 1), *w = o;
    for (const char *p = s ? s : ""; *p; p++) {
        if (*p == '%' && hexval(p[1]) >= 0 && hexval(p[2]) >= 0) {
            *w++ = (char)(hexval(p[1]) * 16 + hexval(p[2]));
            p += 2;
        } else if (*p == '+') {
            *w++ = ' ';
        } else {
            *w++ = *p;
        }
    }
    *w = 0;
    return o;
}

char *url_encode(const char *s)
{
    buf_t b; buf_init(&b);
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
        if (isalnum(*p) || *p == '-' || *p == '_' || *p == '.' || *p == '~')
            buf_addc(&b, (char)*p);
        else
            buf_printf(&b, "%%%02X", *p);
    }
    return buf_steal(&b);
}

char *html_escape(const char *s)
{
    buf_t b; buf_init(&b);
    for (const char *p = s ? s : ""; *p; p++) {
        switch (*p) {
        case '&': buf_adds(&b, "&amp;"); break;
        case '<': buf_adds(&b, "&lt;"); break;
        case '>': buf_adds(&b, "&gt;"); break;
        case '"': buf_adds(&b, "&quot;"); break;
        default: buf_addc(&b, *p);
        }
    }
    return buf_steal(&b);
}

void hex_encode(const unsigned char *in, size_t n, char *out)
{
    static const char h[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[i * 2] = h[in[i] >> 4];
        out[i * 2 + 1] = h[in[i] & 15];
    }
    out[n * 2] = 0;
}

static const char b64tab[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

char *b64_encode(const unsigned char *in, size_t n)
{
    size_t olen = ((n + 2) / 3) * 4;
    char *o = xmalloc(olen + 1), *w = o;
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = (unsigned)in[i] << 16;
        if (i + 1 < n) v |= (unsigned)in[i + 1] << 8;
        if (i + 2 < n) v |= in[i + 2];
        *w++ = b64tab[(v >> 18) & 63];
        *w++ = b64tab[(v >> 12) & 63];
        *w++ = (i + 1 < n) ? b64tab[(v >> 6) & 63] : '=';
        *w++ = (i + 2 < n) ? b64tab[v & 63] : '=';
    }
    *w = 0;
    return o;
}

unsigned char *b64_decode(const char *s, size_t *outlen)
{
    size_t n = strlen(s ? s : "");
    unsigned char *o = xmalloc(n / 4 * 3 + 4), *w = o;
    int quad[4], q = 0;
    for (const char *p = s; p && *p; p++) {
        const char *t;
        if (*p == '=' || isspace((unsigned char)*p)) {
            if (*p == '=') { quad[q++] = 0; }
        } else if ((t = strchr(b64tab, *p)) != NULL) {
            quad[q++] = (int)(t - b64tab);
        } else continue;
        if (q == 4) {
            unsigned v = (unsigned)((quad[0] << 18) | (quad[1] << 12) |
                                    (quad[2] << 6) | quad[3]);
            *w++ = (unsigned char)(v >> 16);
            *w++ = (unsigned char)(v >> 8);
            *w++ = (unsigned char)v;
            q = 0;
        }
    }
    size_t real = (size_t)(w - o);
    {
        /* subtract padding */
        size_t pad = 0;
        for (const char *p = s + n; p > s && (p[-1] == '=' || isspace((unsigned char)p[-1])); p--)
            if (p[-1] == '=') pad++;
        real -= pad;
    }
    o[real] = 0;
    if (outlen) *outlen = real;
    return o;
}

char *b64url_encode(const unsigned char *in, size_t n)
{
    char *s = b64_encode(in, n);
    for (char *p = s; *p; p++) {
        if (*p == '+') *p = '-';
        else if (*p == '/') *p = '_';
    }
    /* strip padding like JWT/Go's RawURLEncoding variant is not used by the
       stock server, which keeps standard base64 for the payload. */
    return s;
}

unsigned char *b64url_decode(const char *s, size_t *outlen)
{
    size_t n = strlen(s ? s : "");
    char *t = xmalloc(n + 5);
    size_t j = 0;
    for (const char *p = s; p && *p; p++) {
        if (*p == '-') t[j++] = '+';
        else if (*p == '_') t[j++] = '/';
        else t[j++] = *p;
    }
    while (j % 4) t[j++] = '=';
    t[j] = 0;
    unsigned char *o = b64_decode(t, outlen);
    free(t);
    return o;
}

/* ---------- SHA-1 ---------- */
#define ROL32(x, n) (((x) << (n)) | ((x) >> (32 - (n))))
void sha1(const void *data, size_t n, unsigned char out[20])
{
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    size_t total = ((n + 8) / 64 + 1) * 64;
    unsigned char *m = xcalloc(total, 1);
    memcpy(m, data, n);
    m[n] = 0x80;
    uint64_t bits = (uint64_t)n * 8;
    for (int i = 0; i < 8; i++) m[total - 1 - (size_t)i] = (unsigned char)(bits >> (i * 8));
    for (size_t off = 0; off < total; off += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; i++)
            w[i] = (uint32_t)m[off + i * 4] << 24 | (uint32_t)m[off + i * 4 + 1] << 16 |
                   (uint32_t)m[off + i * 4 + 2] << 8 | m[off + i * 4 + 3];
        for (int i = 16; i < 80; i++) w[i] = ROL32(w[i-3]^w[i-8]^w[i-14]^w[i-16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6; }
            uint32_t t = ROL32(a, 5) + f + e + k + w[i];
            e = d; d = c; c = ROL32(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    for (int i = 0; i < 5; i++) {
        out[i*4] = (unsigned char)(h[i] >> 24);
        out[i*4+1] = (unsigned char)(h[i] >> 16);
        out[i*4+2] = (unsigned char)(h[i] >> 8);
        out[i*4+3] = (unsigned char)h[i];
    }
    free(m);
}

/* ---------- SHA-256 ---------- */
static const uint32_t K256[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};

void sha256(const void *data, size_t n, unsigned char out[32])
{
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                     0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    size_t total = ((n + 8) / 64 + 1) * 64;
    unsigned char *m = xcalloc(total, 1);
    memcpy(m, data, n);
    m[n] = 0x80;
    uint64_t bits = (uint64_t)n * 8;
    for (int i = 0; i < 8; i++) m[total - 1 - (size_t)i] = (unsigned char)(bits >> (i * 8));
    for (size_t off = 0; off < total; off += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; i++)
            w[i] = (uint32_t)m[off+i*4]<<24 | (uint32_t)m[off+i*4+1]<<16 |
                   (uint32_t)m[off+i*4+2]<<8 | m[off+i*4+3];
        for (int i = 16; i < 64; i++) {
            uint32_t s0 = ROL32(w[i-15],25) ^ ROL32(w[i-15],14) ^ (w[i-15] >> 3);
            uint32_t s1 = ROL32(w[i-2],15) ^ ROL32(w[i-2],13) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; i++) {
            uint32_t S1 = ROL32(e,26) ^ ROL32(e,21) ^ ROL32(e,7);
            uint32_t ch = (e & f) ^ (~e & g);
            uint32_t t1 = hh + S1 + ch + K256[i] + w[i];
            uint32_t S0 = ROL32(a,30) ^ ROL32(a,19) ^ ROL32(a,10);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=hh;
    }
    for (int i = 0; i < 8; i++) {
        out[i*4]=(unsigned char)(h[i]>>24); out[i*4+1]=(unsigned char)(h[i]>>16);
        out[i*4+2]=(unsigned char)(h[i]>>8); out[i*4+3]=(unsigned char)h[i];
    }
    free(m);
}

void hmac_sha256(const void *key, size_t klen, const void *data, size_t n,
                 unsigned char out[32])
{
    unsigned char k[64] = {0}, ipad[64], opad[64], inner[32];
    if (klen > 64) sha256(key, klen, k);
    else memcpy(k, key, klen);
    for (int i = 0; i < 64; i++) { ipad[i] = k[i] ^ 0x36; opad[i] = k[i] ^ 0x5c; }
    buf_t b; buf_init(&b);
    buf_add(&b, ipad, 64); buf_add(&b, data, n);
    sha256(b.data, b.len, inner);
    buf_free(&b);
    buf_init(&b);
    buf_add(&b, opad, 64); buf_add(&b, inner, 32);
    sha256(b.data, b.len, out);
    buf_free(&b);
}

/* ---------- MD5 (for SSH-compatible md5crypt) ---------- */
void md5(const void *data, size_t n, unsigned char out[16])
{
    static const uint32_t T[64] = {
        0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,
        0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
        0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,
        0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
        0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,
        0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
        0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,
        0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391};
    static const int S[64] = {7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,
        5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,
        4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,
        6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21};
    uint32_t a0=0x67452301,b0=0xefcdab89,c0=0x98badcfe,d0=0x10325476;
    size_t total=((n+8)/64+1)*64;
    unsigned char *m=xcalloc(total,1);
    memcpy(m,data,n);
    m[n]=0x80;
    uint64_t bits=(uint64_t)n*8;
    for(int i=0;i<8;i++) m[total-8+(size_t)i]=(unsigned char)(bits>>(i*8));
    for(size_t off=0;off<total;off+=64){
        uint32_t M[16];
        for(int i=0;i<16;i++) M[i]=(uint32_t)m[off+i*4]|(uint32_t)m[off+i*4+1]<<8|
                                  (uint32_t)m[off+i*4+2]<<16|(uint32_t)m[off+i*4+3]<<24;
        uint32_t A=a0,B=b0,C=c0,D=d0;
        for(int i=0;i<64;i++){
            uint32_t F; int g;
            if(i<16){F=(B&C)|(~B&D);g=i;}
            else if(i<32){F=(D&B)|(~D&C);g=(5*i+1)%16;}
            else if(i<48){F=B^C^D;g=(3*i+5)%16;}
            else {F=C^(B|~D);g=(7*i)%16;}
            uint32_t tmp=D; D=C; C=B;
            B=B+ROL32(A+F+T[i]+M[g],S[i]);
            A=tmp;
        }
        a0+=A;b0+=B;c0+=C;d0+=D;
    }
    uint32_t hs[4]={a0,b0,c0,d0};
    for(int i=0;i<16;i++) out[i]=(unsigned char)(hs[i/4]>>((i%4)*8));
    free(m);
}

char *md5crypt(const char *password, const char *salt)
{
    static const char itoa64[] =
        "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    char slt[9];
    size_t sl = 0;
    if (salt && !strncmp(salt, "$1$", 3)) salt += 3;
    while (salt && salt[sl] && salt[sl] != '$' && sl < 8) { slt[sl] = salt[sl]; sl++; }
    slt[sl] = 0;
    const char *pw = password ? password : "";
    size_t pl = strlen(pw);

    unsigned char final[16];
    {
        buf_t b; buf_init(&b);
        buf_add(&b, pw, pl); buf_adds(&b, slt); buf_add(&b, pw, pl);
        md5(b.data, b.len, final);
        buf_free(&b);
    }
    unsigned char *alt = xmalloc(pl * 2 + sl + 32);
    size_t alen = 0;
    for (size_t i = pl; i > 0; ) {
        size_t take = i > 16 ? 16 : i;
        memcpy(alt + alen, final, take);
        alen += take;
        i = (i > 16) ? i - 16 : 0;
    }
    size_t i = pl;
    while (i) {
        alt[alen++] = (unsigned char)((i & 1) ? 0 : pw[0]);
        i >>= 1;
    }
    md5(alt, alen, final);
    free(alt);

    for (int r = 0; r < 1000; r++) {
        buf_t b; buf_init(&b);
        if (r & 1) buf_add(&b, pw, pl); else buf_add(&b, final, 16);
        if (r % 3) buf_adds(&b, slt);
        if (r % 7) buf_add(&b, pw, pl);
        if (r & 1) buf_add(&b, final, 16); else buf_add(&b, pw, pl);
        md5(b.data, b.len, final);
        buf_free(&b);
    }

    char out[64];
    int n = snprintf(out, sizeof(out), "$1$%s$", slt);
    /* standard base64 ordering */
    {
        static const int idx[5][3] = {{0,6,12},{1,7,13},{2,8,14},{3,9,15},{4,10,5}};
        for (int k = 0; k < 5; k++) {
            unsigned v = (unsigned)final[idx[k][0]]<<16 |
                         (unsigned)final[idx[k][1]]<<8 |
                         (unsigned)final[idx[k][2]];
            out[n++] = itoa64[v & 0x3f];
            out[n++] = itoa64[(v >> 6) & 0x3f];
            out[n++] = itoa64[(v >> 12) & 0x3f];
            out[n++] = itoa64[(v >> 18) & 0x3f];
        }
        unsigned v = final[11];
        out[n++] = itoa64[v & 0x3f];
        out[n++] = itoa64[(v >> 6) & 0x3f];
    }
    out[n] = 0;
    return xstrdup(out);
}

int md5crypt_verify(const char *password, const char *hash)
{
    if (!hash) return 0;
    char *calc = md5crypt(password, hash);
    int ok = str_eq(calc, hash);
    free(calc);
    return ok;
}

char *random_hex(size_t bytes)
{
    unsigned char *d = xmalloc(bytes);
    int ok = 0;
    FILE *f = fopen(rooted("/dev/urandom"), "rb");
    if (f) { ok = fread(d, 1, bytes, f) == bytes; fclose(f); }
    if (!ok) {
        struct timeval tv; gettimeofday(&tv, NULL);
        for (size_t i = 0; i < bytes; i++)
            d[i] = (unsigned char)(tv.tv_usec ^ (tv.tv_sec >> (i % 8)) ^ i * 31);
    }
    char *h = xmalloc(bytes * 2 + 1);
    hex_encode(d, bytes, h);
    free(d);
    return h;
}

char *rooted(const char *path)
{
    static char ring[8][PATH_MAX];
    static int slot = 0;
    char *out = ring[slot++ & 7];
    if (g_root[0] && path && path[0] == '/') {
        snprintf(out, PATH_MAX, "%s%s", g_root, path);
        /* test mode: kernel interfaces always come from the live system */
        if (g_util_mock && (!strncmp(path, "/proc/", 6) || !strncmp(path, "/sys/", 5)) &&
            access(out, F_OK))
            snprintf(out, PATH_MAX, "%s", path);
    } else {
        snprintf(out, PATH_MAX, "%s", path ? path : "");
    }
    return out;
}

char *read_file(const char *path, size_t *len)
{
    struct stat st;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        if (len) *len = 0;
        return NULL;
    }
    FILE *f = fopen(path, "rb");
    if (!f) { if (len) *len = 0; return NULL; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz < 0) sz = 0;
    if (sz > (64L << 20)) {
        fprintf(stderr, "mk7d: refusing oversized read of %s (%ld bytes)\n", path, sz);
        fclose(f);
        if (len) *len = 0;
        return NULL;
    }
    rewind(f);
    char *p = xmalloc((size_t)sz + 1);
    size_t rd = fread(p, 1, (size_t)sz, f);
    p[rd] = 0;
    fclose(f);
    if (len) *len = rd;
    return p;
}

int write_file(const char *path, const void *data, size_t len)
{
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t w = fwrite(data, 1, len, f);
    int rc = (w == len) ? 0 : -1;
    if (fclose(f) != 0) rc = -1;
    return rc;
}

int append_file(const char *path, const void *data, size_t len)
{
    FILE *f = fopen(path, "ab");
    if (!f) return -1;
    size_t w = fwrite(data, 1, len, f);
    int rc = (w == len) ? 0 : -1;
    if (fclose(f) != 0) rc = -1;
    return rc;
}

int file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

int dir_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

int mkdir_p(const char *path, mode_t mode)
{
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof(tmp), "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            if (mkdir(tmp, mode) && errno != EEXIST) return -1;
            *p = '/';
        }
    }
    return mkdir(tmp, mode) && errno != EEXIST ? -1 : 0;
}

int rmrf(const char *path)
{
    struct stat st;
    if (lstat(path, &st)) return -1;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        if (!d) return -1;
        struct dirent *de;
        while ((de = readdir(d))) {
            if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
            char *sub = path_join(path, de->d_name);
            rmrf(sub);
            free(sub);
        }
        closedir(d);
        return rmdir(path);
    }
    return unlink(path);
}

long file_size(const char *path)
{
    struct stat st;
    return stat(path, &st) ? -1 : (long)st.st_size;
}

char *path_join(const char *a, const char *b)
{
    if (!a || !*a) return xstrdup(b ? b : "");
    if (!b || !*b) return xstrdup(a);
    size_t la = strlen(a);
    if (a[la - 1] == '/') return xasprintf("%s%s", a, b);
    return xasprintf("%s/%s", a, b);
}

int run_argv(char **argv, char **out, size_t *outlen, int timeout_ms)
{
    int pfd[2];
    if (out) { *out = NULL; if (outlen) *outlen = 0; }
    if (pipe(pfd)) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(pfd[0]); close(pfd[1]); return -1; }
    if (pid == 0) {
        dup2(pfd[1], 1);
        dup2(pfd[1], 2);
        close(pfd[0]); close(pfd[1]);
        int dn = open("/dev/null", O_RDONLY);
        if (dn >= 0) { dup2(dn, 0); close(dn); }
        setpgid(0, 0);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(pfd[1]);
    buf_t b; buf_init(&b);
    long long deadline = timeout_ms > 0 ? now_ms() + timeout_ms : 0;
    char chunk[4096];
    int status = 0, killed = 0;
    for (;;) {
        fd_set rf;
        FD_ZERO(&rf); FD_SET(pfd[0], &rf);
        struct timeval tv = {0, 200000};
        int sel = select(pfd[0] + 1, &rf, NULL, NULL, &tv);
        if (sel > 0) {
            ssize_t n = read(pfd[0], chunk, sizeof(chunk));
            if (n > 0) buf_add(&b, chunk, (size_t)n);
            else if (n == 0) break;
        }
        if (deadline && now_ms() > deadline) {
            kill(-pid, SIGKILL);
            killed = 1;
        }
        int st;
        pid_t w = waitpid(pid, &st, WNOHANG);
        if (w == pid) {
            status = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
            /* drain */
            ssize_t dn;
            while ((dn = read(pfd[0], chunk, sizeof(chunk))) > 0)
                buf_add(&b, chunk, (size_t)dn);
            break;
        }
    }
    close(pfd[0]);
    if (killed) status = -2;
    if (out) { *out = buf_steal(&b); if (outlen) *outlen = strlen(*out); }
    else buf_free(&b);
    return status;
}

int run_shell(const char *cmd, char **out, size_t *outlen, int timeout_ms)
{
    char *argv[] = {"/bin/sh", "-c", (char *)cmd, NULL};
    return run_argv(argv, out, outlen, timeout_ms);
}

int run_shell_quiet(const char *cmd)
{
    char *out = NULL;
    int rc = run_shell(cmd, &out, NULL, 30000);
    free(out);
    return rc;
}

long long now_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

time_t now_sec(void) { return time(NULL); }

void iso8601(time_t t, char *out, size_t n)
{
    struct tm tm;
    gmtime_r(&t, &tm);
    strftime(out, n, "%Y-%m-%dT%H:%M:%SZ", &tm);
}

void http_date(char *out, size_t n)
{
    struct tm tm;
    time_t t = time(NULL);
    gmtime_r(&t, &tm);
    strftime(out, n, "%a, %d %b %Y %H:%M:%S GMT", &tm);
}

static int g_loglevel = LOG_INFO;
static const char *g_ident = "mk7d";

void log_init(const char *ident) { if (ident) g_ident = ident; }
void log_set_level(int level) { g_loglevel = level; }

void log_msg(int level, const char *fmt, ...)
{
    if (level < g_loglevel) return;
    static const char *names[] = {"DEBG", "INFO", "WARN", "ERR "};
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    char ts[32];
    strftime(ts, sizeof(ts), "%H:%M:%S", &tm);
    fprintf(stderr, "%s %s %s: ", ts, names[level & 3], g_ident);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}
