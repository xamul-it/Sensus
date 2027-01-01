/* What src/clusterout.c needs of the unit, for a build on the PC (tests/clusterout.py). The names are the stand-in's own, so that
 * nothing of the PC's Windows is called. */
#pragma once
#include <stddef.h>
typedef void *HANDLE;
typedef unsigned long DWORD;
typedef int BOOL;
#define INVALID_HANDLE_VALUE ((HANDLE)(size_t)-1)
#define GENERIC_WRITE 0x40000000u
#define CREATE_ALWAYS 2
#define FILE_ATTRIBUTE_NORMAL 0x80
#define CreateFileW t_create
#define WriteFile t_write
#define FlushFileBuffers t_flush
#define CloseHandle t_close
#define DeleteFileW t_delete
#define GetTickCount t_tick
#define wsprintfW t_name
#define ihu_file_exists t_exists
HANDLE CreateFileW(const wchar_t *name, DWORD access, DWORD share, void *security, DWORD how, DWORD flags, HANDLE like);
BOOL WriteFile(HANDLE h, const void *p, DWORD n, DWORD *put, void *later);
BOOL FlushFileBuffers(HANDLE h);
BOOL CloseHandle(HANDLE h);
BOOL DeleteFileW(const wchar_t *name);
DWORD GetTickCount(void);
int wsprintfW(wchar_t *to, const wchar_t *f, ...);
BOOL ihu_file_exists(const wchar_t *name);
