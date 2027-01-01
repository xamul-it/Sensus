#pragma once
#include <stddef.h>
#include <stdarg.h>
typedef struct FILE FILE;
int snprintf(char *, size_t, const char *, ...);
int sscanf(const char *, const char *, ...);
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
