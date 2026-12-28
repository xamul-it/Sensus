#pragma once
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>
#include <string.h>
typedef uint32_t DWORD; typedef int32_t LONG; typedef void *HANDLE;
typedef struct { DWORD dwFileAttributes; wchar_t cFileName[260]; } WIN32_FIND_DATAW;
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u
#define FILE_SHARE_READ 1
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define CREATE_NEW 1
#define FILE_ATTRIBUTE_NORMAL 0x80
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define INVALID_FILE_ATTRIBUTES 0xffffffffu
#define FILE_END 2
HANDLE CreateFileW(const wchar_t *,DWORD,DWORD,void *,DWORD,DWORD,void *);
int ReadFile(HANDLE,void *,DWORD,DWORD *,void *); int WriteFile(HANDLE,const void *,DWORD,DWORD *,void *);
DWORD GetFileSize(HANDLE,DWORD *); DWORD SetFilePointer(HANDLE,LONG,LONG *,DWORD);
int FlushFileBuffers(HANDLE); int CloseHandle(HANDLE); int DeleteFileW(const wchar_t *);
int CreateDirectoryW(const wchar_t *,void *); DWORD GetFileAttributesW(const wchar_t *); DWORD GetLastError(void);
HANDLE FindFirstFileW(const wchar_t *,WIN32_FIND_DATAW *); int FindNextFileW(HANDLE,WIN32_FIND_DATAW *); int FindClose(HANDLE);
int wsprintfW(wchar_t *,const wchar_t *,...); unsigned ihu_wcslen(const wchar_t *);
const wchar_t *tile_base(void); void tile_set(const char *,int); void tile_set_text(const char *,const wchar_t *,int);
int host_thread(DWORD (*)(void *),void *);
