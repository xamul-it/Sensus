/* repack.c - the Audio category changed the way an update changes it.
 *
 * The installed app folder is put into a zip, stored, with another category in the copy of ManifestFile.ini and its
 * ApplicationVersion one higher, and QtArbiter, the unit's app manager, is asked to install it as an update
 * (IPI_QtArbiter::NotifyInstall). It then closes this program and puts the files in place. The installed files are not
 * written to. QtArbiter does not answer: if this program is still here a while later, the update was not taken.
 *
 * Releases are numbered in steps of ten, so that the numbers made here stay below the next one.
 * Not tried on a car yet. tests/repack_test.py runs the zip on a PC. */
#ifdef REPACK_HOST
#include "repack_host.h"
#else
#include "unit.h"
#endif
#include "labmanifest.h"
#include "repack.h"

#define APP_ID L"0x000000E9"
#define HAND L"\\HDD3\\homebrew\\AAProdigyRadioLab"
#define UNPACK L"\\HDD7\\Qt\\" APP_ID
#define CHUNK 32768u
#define CENTRAL 32768u

static volatile int state = REPACK_IDLE;
static int wanted_category;

typedef struct {
  HANDLE f;
  unsigned pos, count, used;                          /* in the zip; files; bytes of the central directory */
  unsigned char central[CENTRAL], buf[CHUNK];
} zip;

static unsigned crc_add(unsigned crc, const unsigned char *p, unsigned n)
{
  crc = ~crc;
  while (n--) {
    crc ^= *p++;
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
  }
  return ~crc;
}

static void le16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
static void le32(unsigned char *p, unsigned v) { le16(p, v); le16(p + 2, v >> 16); }

static int put(zip *z, const void *p, unsigned n)
{
  DWORD done = 0;
  if (!WriteFile(z->f, p, n, &done, 0) || done != n) return 0;
  z->pos += n;
  return 1;
}

/* One file, from memory (mem) or from a handle. The header goes first with nothing in it and is filled in afterwards. */
static int entry(zip *z, const char *name, const unsigned char *mem, unsigned memn, HANDLE in)
{
  unsigned char h[30] = { 0 }, c[46] = { 0 };
  unsigned len = 0, crc = 0, size = 0, at = z->pos, end;
  while (name[len]) len++;
  if (z->used + 46 + len > CENTRAL) return 0;
  le32(h, 0x04034b50u); le16(h + 4, 20); le16(h + 12, 0x21); le16(h + 26, len);          /* stored; 1 January 1980 */
  if (!put(z, h, 30) || !put(z, name, len)) return 0;
  if (mem) {
    crc = crc_add(0, mem, memn); size = memn;
    if (!put(z, mem, memn)) return 0;
  } else {
    DWORD got = 0, whole = GetFileSize(in, 0);
    for (;;) {
      if (!ReadFile(in, z->buf, CHUNK, &got, 0)) return 0;
      if (!got) break;
      crc = crc_add(crc, z->buf, got); size += got;
      if (!put(z, z->buf, got)) return 0;
    }
    if (size != whole) return 0;
  }
  end = z->pos;
  le32(h + 14, crc); le32(h + 18, size); le32(h + 22, size);
  if (SetFilePointer(z->f, (LONG)(at + 14), 0, FILE_BEGIN) != at + 14) return 0;
  { DWORD done = 0; if (!WriteFile(z->f, h + 14, 12, &done, 0) || done != 12) return 0; }
  if (SetFilePointer(z->f, (LONG)end, 0, FILE_BEGIN) != end) return 0;
  le32(c, 0x02014b50u); le16(c + 4, 20); le16(c + 6, 20); le16(c + 14, 0x21);
  le32(c + 16, crc); le32(c + 20, size); le32(c + 24, size); le16(c + 28, len); le32(c + 42, at);
  for (int i = 0; i < 46; i++) z->central[z->used + i] = c[i];
  for (unsigned i = 0; i < len; i++) z->central[z->used + 46 + i] = (unsigned char)name[i];
  z->used += 46 + len;
  z->count++;
  return 1;
}

/* The manifest with the other category and the next version number. 0: it is not what is expected. */
static unsigned char *manifest_for(const wchar_t *path, int category, unsigned *size, unsigned *version)
{
  static const char key[] = "ApplicationVersion";
  DWORD n = 0;
  unsigned char *p = (unsigned char *)ihu_read_file(path, &n), *out;
  int at = lab_category_offset(p, n);
  unsigned i, j = 0, k = 0, v = 0, first, digits = 0, o = 0;
  char text[12];
  if (at < 0) { if (p) ihu_free(p); return 0; }
  for (i = 2; i + 2 * sizeof key < n; i += 2) {
    for (k = 0; k < sizeof key - 1 && p[i + 2 * k] == (unsigned char)key[k] && !p[i + 2 * k + 1]; k++) {}
    if (k == sizeof key - 1) { j = i + 2 * k; break; }
  }
  while (j && j + 1 < n && (p[j] == ' ' || p[j] == '\t' || p[j] == '=')) j += 2;
  for (first = j; j && j + 1 < n && !p[j + 1] && p[j] >= '0' && p[j] <= '9'; j += 2) v = v * 10 + (p[j] - '0');
  if (!j || j == first || v > 100000000u || !(out = (unsigned char *)ihu_alloc(n + 32))) { ihu_free(p); return 0; }
  *version = ++v;
  while (v) { text[digits++] = (char)('0' + v % 10); v /= 10; }
  p[at] = (unsigned char)('0' + category);
  for (i = 0; i < first; i++) out[o++] = p[i];
  while (digits) { out[o++] = (unsigned char)text[--digits]; out[o++] = 0; }
  for (i = j; i < n; i++) out[o++] = p[i];
  *size = o;
  ihu_free(p);
  return out;
}

/* dir ends in a backslash; rel is the folder's name in the zip, ending in '/' or empty */
static int folder(zip *z, const wchar_t *dir, const char *rel, const unsigned char *manifest, unsigned manifest_n, int depth)
{
  wchar_t path[320];
  WIN32_FIND_DATAW fd;
  char name[200];
  int ok = 1;
  if (depth > 6) return 0;
  wsprintfW(path, L"%s*", dir);
  HANDLE find = FindFirstFileW(path, &fd);
  if (find == INVALID_HANDLE_VALUE) return depth > 0;  /* an empty folder; the app folder itself is never one */
  do {
    unsigned k = 0, m = 0;
    if (fd.cFileName[0] == '.' && (!fd.cFileName[1] || (fd.cFileName[1] == '.' && !fd.cFileName[2]))) continue;
    while (rel[k] && k < 150) { name[k] = rel[k]; k++; }
    while (fd.cFileName[m] && fd.cFileName[m] < 127 && k < 197) name[k++] = (char)fd.cFileName[m++];
    if (fd.cFileName[m]) { ok = 0; break; }            /* a name that cannot be kept as it is */
    name[k] = 0;
    wsprintfW(path, L"%s%s", dir, fd.cFileName);
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
      wchar_t sub[320];
      wsprintfW(sub, L"%s\\", path);
      name[k++] = '/'; name[k] = 0;
      ok = folder(z, sub, name, manifest, manifest_n, depth + 1);
    } else {
      const char *want = "ManifestFile.ini";
      unsigned w = 0;
      while (want[w] && name[w] == want[w]) w++;
      if (!want[w] && !name[w]) ok = entry(z, name, manifest, manifest_n, 0);
      else {
        HANDLE in = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
        ok = in != INVALID_HANDLE_VALUE && entry(z, name, 0, 0, in);
        if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
      }
    }
    if (!ok) LOG("[repack] %s could not be packed, error %u", name, GetLastError());
  } while (ok && FindNextFileW(find, &fd));
  FindClose(find);
  return ok;
}

int repack_build(const wchar_t *app, const wchar_t *path, int category, unsigned *version)
{
  wchar_t manifest_path[320];
  unsigned manifest_n = 0, files = 0, bytes = 0;
  unsigned char *manifest, end[22] = { 0 };
  int ok;
  if (category < 0 || category > 3) return 0;
  wsprintfW(manifest_path, L"%sManifestFile.ini", app);
  manifest = manifest_for(manifest_path, category, &manifest_n, version);
  if (!manifest) { LOG("[repack] the manifest cannot be read"); return 0; }
  zip *z = (zip *)ihu_alloc(sizeof *z);
  if (!z) { ihu_free(manifest); return 0; }
  z->pos = z->count = z->used = 0;
  z->f = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  ok = z->f != INVALID_HANDLE_VALUE && folder(z, app, "", manifest, manifest_n, 0);
  if (ok) {
    le32(end, 0x06054b50u); le16(end + 8, z->count); le16(end + 10, z->count); le32(end + 12, z->used); le32(end + 16, z->pos);
    ok = put(z, z->central, z->used) && put(z, end, 22) && FlushFileBuffers(z->f);
  }
  files = z->count; bytes = z->pos;
  if (z->f != INVALID_HANDLE_VALUE) CloseHandle(z->f);
  ihu_free(z);
  ihu_free(manifest);
  if (!ok) DeleteFileW(path);
  LOG("[repack] category %d, version %u: %u files, %u bytes, %s", category, *version, files, bytes, ok ? "packed" : "NOT packed");
  return ok;
}

#ifndef REPACK_HOST
/* NotifyInstall(type, { NString id, NString path }). An NString is 8 bytes; the structure goes by reference and the
 * function called destroys it (SPAppstore's docs/qtarbiter.md). */
typedef struct { int (*notify)(int type, void *info); u32 info[4]; volatile int result; } call;
static DWORD notify_thread(void *arg)
{
  call *c = (call *)arg;
  c->result = c->notify(0, c->info);                   /* 0: an update of an installed app */
  return 0;
}

static int ask_unit(const wchar_t *path)
{
  static u32 iface[512];
  static call c;
  HANDLE standard = LoadLibraryW(L"NStandardLib.dll"), ipi = LoadLibraryW(L"IPILib.dll");
  void *(*text)(void *, const wchar_t *);
  void *(*instance)(void);
  void (*make)(void *);
  if (!standard || !ipi) { LOG("[repack] IPILib or NStandardLib cannot be loaded"); return 0; }
  text = (void *(*)(void *, const wchar_t *))GetProcAddressW(standard, L"??0NString@@QAA@PB_W@Z");
  c.notify = (int (*)(int, void *))GetProcAddressW(ipi, L"?NotifyInstall@IPI_QtArbiter@@SA?AW4IPI_RESULT@@W4IPI_QTARBITER_INSTALL_TYPE@@UIPI_QTARBITER_INSTALL_INFO@@@Z");
  instance = (void *(*)(void))GetProcAddressW(ipi, L"?GetInstance@IPI_ExternalInterface@@KAPAV1@XZ");
  make = (void (*)(void *))GetProcAddressW(ipi, L"??_FIPI_ExternalInterface@@QAAXXZ");
  if (!text || !c.notify || !instance || !make) { LOG("[repack] IPILib lacks a function"); return 0; }
  if (!instance()) { make(iface); if (!instance()) { LOG("[repack] no IPI_ExternalInterface"); return 0; } }
  text(&c.info[0], APP_ID);
  text(&c.info[2], path);
  c.result = -1;
  HANDLE h = thread_start("repack notify", notify_thread, &c, 0, 251);
  if (!h) return 0;
  int answered = WaitForSingleObject(h, 15000) == 0;
  CloseHandle(h);
  LOG("[repack] NotifyInstall: %s, %d (0 is taken)", answered ? "answered" : "no answer in 15 s", c.result);
  return answered && c.result == 0;
}

static int there(const wchar_t *path) { return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES; }

static DWORD run(void *unused)
{
  (void)unused;
  static const wchar_t *const path = HAND L"\\" APP_ID L".zip";
  unsigned version = 0;
  int started = 0;
  if (there(UNPACK)) { LOG("[repack] an unpack folder is there already: the unit is not asked"); state = REPACK_REFUSED; return 0; }
  CreateDirectoryW(L"\\HDD3\\homebrew", 0);
  CreateDirectoryW(HAND, 0);
  if (!repack_build(g_app, path, wanted_category, &version)) { state = REPACK_NOT_PACKED; return 0; }
  if (!ask_unit(path)) { DeleteFileW(path); state = REPACK_REFUSED; return 0; }
  state = REPACK_HANDED;
  /* from here on the unit is expected to close this program */
  for (int i = 0; i < 1800; i++) {
    Sleep(100);
    if (there(UNPACK)) { if (!started) LOG("[repack] the unit is unpacking"); started = 1; continue; }
    if (started) {                                     /* the unpack folder has gone and this program is still here */
      Sleep(8000);
      LOG("[repack] the unpack folder has gone, the zip is %s", there(path) ? "still there: rolled back" : "gone");
      break;
    }
    if (i == 200) { LOG("[repack] not started within 20 s"); break; }
  }
  DeleteFileW(path);
  state = REPACK_REFUSED;
  return 0;
}

void repack_start(int category)
{
  if (state == REPACK_WORKING || state == REPACK_HANDED || category < 0 || category > 3) return;
  wanted_category = category;
  state = REPACK_WORKING;
  if (!thread_start("repack", run, 0, 131072, 251)) state = REPACK_NOT_PACKED;
}

int repack_state(void) { return state; }
#endif
