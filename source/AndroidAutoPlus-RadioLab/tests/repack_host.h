/* What src/repack.c takes from Windows CE, on a PC, for tests/repack_test.py. */
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wchar.h>
typedef unsigned DWORD; typedef int LONG; typedef void *HANDLE; typedef unsigned u32;
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
enum { GENERIC_READ = 1, GENERIC_WRITE = 2, FILE_SHARE_READ = 1, FILE_SHARE_WRITE = 2, CREATE_ALWAYS = 2, OPEN_EXISTING = 3,
       FILE_ATTRIBUTE_NORMAL = 0x80, FILE_ATTRIBUTE_DIRECTORY = 0x10, FILE_BEGIN = 0 };
#define LOG(...) (printf(__VA_ARGS__), putchar('\n'))
typedef struct { DWORD dwFileAttributes; wchar_t cFileName[260]; } WIN32_FIND_DATAW;

static void narrow(const wchar_t *w, char *a) { for (; *w; w++) *a++ = *w == '\\' ? '/' : (char)*w; *a = 0; }
static void wsprintfW(wchar_t *o, const wchar_t *f, ...)                  /* only %s, of wide text */
{
  va_list ap; va_start(ap, f);
  for (; *f; f++) if (f[0] == '%' && f[1] == 's') { const wchar_t *s = va_arg(ap, const wchar_t *); while (*s) *o++ = *s++; f++; } else *o++ = *f;
  *o = 0; va_end(ap);
}
static void *ihu_alloc(size_t n) { return calloc(1, n); }
#define ihu_free free
static DWORD GetLastError(void) { return 0; }
static HANDLE CreateFileW(const wchar_t *p, int access, int share, void *sa, int disp, int flags, void *t)
{
  char a[600]; narrow(p, a);
  int fd = open(a, disp == CREATE_ALWAYS ? O_RDWR | O_CREAT | O_TRUNC : O_RDONLY, 0644);
  return fd < 0 ? INVALID_HANDLE_VALUE : (HANDLE)(size_t)(fd + 1);
}
#define FD(h) ((int)(size_t)(h) - 1)
static int ReadFile(HANDLE h, void *b, DWORD n, DWORD *got, void *x) { ssize_t r = read(FD(h), b, n); *got = r < 0 ? 0 : (DWORD)r; return r >= 0; }
static int WriteFile(HANDLE h, const void *b, DWORD n, DWORD *put, void *x) { ssize_t r = write(FD(h), b, n); *put = r < 0 ? 0 : (DWORD)r; return r >= 0; }
static DWORD SetFilePointer(HANDLE h, LONG at, void *x, int from) { return (DWORD)lseek(FD(h), at, SEEK_SET); }
static DWORD GetFileSize(HANDLE h, void *x) { struct stat s; fstat(FD(h), &s); return (DWORD)s.st_size; }
static int FlushFileBuffers(HANDLE h) { return 1; }
static void CloseHandle(HANDLE h) { close(FD(h)); }
static int DeleteFileW(const wchar_t *p) { char a[600]; narrow(p, a); return !unlink(a); }
static void *ihu_read_file(const wchar_t *p, DWORD *n)
{
  char a[600]; narrow(p, a); FILE *f = fopen(a, "rb"); if (!f) return 0;
  unsigned char *b = malloc(200000); *n = (DWORD)fread(b, 1, 200000, f); fclose(f); return b;
}
typedef struct { DIR *d; char dir[600]; } finder;
static int FindNextFileW(HANDLE h, WIN32_FIND_DATAW *out)
{
  finder *f = h; struct dirent *e = readdir(f->d); if (!e) return 0;
  char a[900]; struct stat s; snprintf(a, sizeof a, "%s%s", f->dir, e->d_name); stat(a, &s);
  out->dwFileAttributes = S_ISDIR(s.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
  size_t i = 0; for (; e->d_name[i]; i++) out->cFileName[i] = (unsigned char)e->d_name[i]; out->cFileName[i] = 0;
  return 1;
}
static HANDLE FindFirstFileW(const wchar_t *pattern, WIN32_FIND_DATAW *out)
{
  finder *f = calloc(1, sizeof *f); narrow(pattern, f->dir); f->dir[strlen(f->dir) - 1] = 0;
  if (!(f->d = opendir(f->dir)) || !FindNextFileW(f, out)) { free(f); return INVALID_HANDLE_VALUE; }
  return f;
}
static void FindClose(HANDLE h) { closedir(((finder *)h)->d); free(h); }
