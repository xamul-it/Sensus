/* util.h - small helpers that need neither Windows nor a C library */
#pragma once
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
#ifdef __cplusplus
extern "C" {
#endif
void *memcpy(void *d, const void *s, size_t n);
void *memmove(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
int memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);

/* %d %u %x %s %c %% with an optional zero-padded width (%02x), %S: a 16-bit string. Always terminated. Returns the length. */
int fmt_v(char *out, int cap, const char *f, va_list ap);
int fmt(char *out, int cap, const char *f, ...);
int str_eq(const char *a, const char *b);
int str_int(const char *s, int otherwise);
/* "aa bb cc ..." of at most `most` bytes */
const char *hex_text(char *out, int cap, const u8 *p, u32 n, u32 most);

/* protobuf: writing. An overflow sets n to -1 and is then kept. */
typedef struct { u8 *b; int n, cap; } pbw;
void pb_init(pbw *w, u8 *b, int cap);
void pb_u64(pbw *w, int field, u64 v);
void pb_int(pbw *w, int field, int v);                 /* int32, enum, bool, uint32 */
void pb_str(pbw *w, int field, const char *s);
void pb_bytes(pbw *w, int field, const u8 *p, int n);
void pb_sub(pbw *w, int field, const pbw *sub);
void pb_packed(pbw *w, int field, const int *v, int n);

/* reading: while (pb_next(&r)) switch (r.field) ... */
typedef struct { const u8 *p, *end; int field, type; u64 v; const u8 *data; u32 len; int bad; } pbr;
void pb_read(pbr *r, const u8 *p, u32 n);
int pb_next(pbr *r);
u64 pb_get(const u8 *p, u32 n, int field, u64 otherwise);
/* the message for the log, "1:5 2:{1:3} 3:"12"". Any app can read the logs, so of a text only its length is given. */
int pb_text(char *out, int cap, const u8 *p, u32 n);
#ifdef __cplusplus
}
#endif
