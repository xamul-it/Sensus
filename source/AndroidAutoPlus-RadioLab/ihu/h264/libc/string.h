#pragma once
#include <stddef.h>
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
void *memmove(void *d, const void *s, size_t n);
int memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
#ifdef __arm__
void *h264_copy(void *to, const void *from, size_t n);  /* arm.S; those of the SDK go byte by byte */
void *h264_fill(void *to, int c, size_t n);
#define memcpy(d, s, n) (__builtin_constant_p(n) && (n) <= 16 ? __builtin_memcpy(d, s, n) : h264_copy(d, s, n))
#define memset(d, c, n) (__builtin_constant_p(n) && (n) <= 16 ? __builtin_memset(d, c, n) : h264_fill(d, c, n))
#endif
