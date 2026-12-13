/* common.h - shared types and helpers for mk7oss
 *
 * Copyright (C) 2026 MK7OSS contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef MK7_COMMON_H
#define MK7_COMMON_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>

#define MK7_VERSION      "2.1.3"
#define MK7_VERSION_LONG "2.1.3 (MK7OSS)"
#define MK7_DEVICE       "standard"
#define MK7_SERVER_PORT  1471

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* ---------- growable byte buffer ---------- */
typedef struct {
    char  *data;
    size_t len;
    size_t cap;
} buf_t;

void  buf_init(buf_t *b);
void  buf_free(buf_t *b);
void  buf_reserve(buf_t *b, size_t extra);
void  buf_add(buf_t *b, const void *p, size_t n);
void  buf_adds(buf_t *b, const char *s);
void  buf_addc(buf_t *b, char c);
void  buf_printf(buf_t *b, const char *fmt, ...);
void  buf_vprintf(buf_t *b, const char *fmt, va_list ap);
char *buf_steal(buf_t *b);

/* ---------- memory ---------- */
void *xmalloc(size_t n);
void *xcalloc(size_t n, size_t sz);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
char *xstrndup(const char *s, size_t n);
char *xasprintf(const char *fmt, ...);

/* ---------- strings ---------- */
int   str_eq(const char *a, const char *b);
int   str_ieq(const char *a, const char *b);
int   str_startswith(const char *s, const char *pfx);
int   str_endswith(const char *s, const char *sfx);
char *str_trim(char *s);
void  str_to_lower(char *s);
char *str_join(const char *a, const char *b);
int   str_split(const char *s, char sep, char ***out, int max);
void  str_freev(char **v, int n);
char *url_decode(const char *s);
char *url_encode(const char *s);
char *html_escape(const char *s);

/* ---------- encoding / hashing ---------- */
void  hex_encode(const unsigned char *in, size_t n, char *out);
char *b64_encode(const unsigned char *in, size_t n);
unsigned char *b64_decode(const char *s, size_t *outlen);
char *b64url_encode(const unsigned char *in, size_t n);
unsigned char *b64url_decode(const char *s, size_t *outlen);
void  sha1(const void *data, size_t n, unsigned char out[20]);
void  sha256(const void *data, size_t n, unsigned char out[32]);
void  sha512(const void *data, size_t n, unsigned char out[64]);
void  hmac_sha256(const void *key, size_t klen, const void *data, size_t n,
                  unsigned char out[32]);
void  md5(const void *data, size_t n, unsigned char out[16]);
char *md5crypt(const char *password, const char *salt); /* "$1$salt$hash" */
int   md5crypt_verify(const char *password, const char *hash);
char *sha2crypt(const char *password, const char *salt_spec, int bits);
int   sha2crypt_verify(const char *password, const char *hash, int bits);
char *random_hex(size_t bytes);

/* ---------- files ---------- */
char *read_file(const char *path, size_t *len);
int   write_file(const char *path, const void *data, size_t len);
int   append_file(const char *path, const void *data, size_t len);
int   file_exists(const char *path);
int   dir_exists(const char *path);
int   mkdir_p(const char *path, mode_t mode);
int   rmrf(const char *path);
long  file_size(const char *path);
char *path_join(const char *a, const char *b);

/* ---------- processes ---------- */
/* Run argv, capture stdout(+stderr if merge), return exit status. */
int  run_argv(char **argv, char **out, size_t *outlen, int timeout_ms);
int  run_shell(const char *cmd, char **out, size_t *outlen, int timeout_ms);
int  run_shell_quiet(const char *cmd);

/* ---------- time ---------- */
long long now_ms(void);
time_t    now_sec(void);
void      iso8601(time_t t, char *out, size_t n);
void      http_date(char *out, size_t n);

/* ---------- logging ---------- */
enum { LOG_DEBUG, LOG_INFO, LOG_WARN, LOG_ERROR };
void log_init(const char *ident);
void log_set_level(int level);
void log_msg(int level, const char *fmt, ...);
#define LOGI(...) log_msg(LOG_INFO, __VA_ARGS__)
#define LOGW(...) log_msg(LOG_WARN, __VA_ARGS__)
#define LOGE(...) log_msg(LOG_ERROR, __VA_ARGS__)
#define LOGD(...) log_msg(LOG_DEBUG, __VA_ARGS__)

/* ---------- global runtime paths ---------- */
extern char g_root[PATH_MAX];   /* "" on device, or test root */
extern int  g_util_mock;
char *rooted(const char *path); /* g_root + path into static ring buffer */

#endif /* MK7_COMMON_H */
