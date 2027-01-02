#include "tile.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <assert.h>

/* Mocks of the Win32 and app functions used by host/learn.c. */
static unsigned char store[40000], usb[60000];
static size_t size, offset, usbsize, usboffset; static int exists, usbexists, usbpresent = 1, failwrite;
static DWORD last_error;
static unsigned char car_now[40], ext_now[14]; static int has_ext_now = 1, connected = 1;
#define STORE ((HANDLE)1)
#define USB ((HANDLE)2)
#define FIND ((HANDLE)3)

struct tile_value { char name[32]; int value; };
static struct tile_value values[64]; static int nvalues;
static int get(const char *name)
{
  for (int i = 0; i < nvalues; i++) if (!strcmp(values[i].name, name)) return values[i].value;
  return -999;
}
const wchar_t *tile_base(void) { return L"\\HDD3\\Qt\\app\\"; }
int wsprintfW(wchar_t *out, const wchar_t *fmt, ...) { va_list v; va_start(v, fmt); int n = vswprintf(out, 320, fmt, v); va_end(v); return n; }
unsigned ihu_wcslen(const wchar_t *s) { return (unsigned)wcslen(s); }
void tile_set(const char *n, int v) {
  for (int i = 0; i < nvalues; i++) if (!strcmp(values[i].name, n)) { values[i].value = v; return; }
  assert(nvalues < 64 && strlen(n) < 32);
  strcpy(values[nvalues].name, n); values[nvalues++].value = v;
}
void tile_set_text(const char *n, const wchar_t *s, int l) { (void)n; (void)s; (void)l; }
int dashboard_snapshot(unsigned char *car, unsigned char *ext, int *has) {
  if (!connected) return 0;
  memcpy(car, car_now, 40); memcpy(ext, ext_now, 14); *has = has_ext_now; return 1;
}
HANDLE CreateFileW(const wchar_t *p, DWORD access, DWORD share, void *sa, DWORD disposition, DWORD flags, void *tmpl) {
  (void)access; (void)share; (void)sa; (void)flags; (void)tmpl;
  if (wcsstr(p, L"learn-v2.bin")) { if (!exists && disposition == OPEN_EXISTING) { last_error = 2; return INVALID_HANDLE_VALUE; } exists = 1; offset = 0; return STORE; }
  if (wcsstr(p, L".csv")) { if (usbexists) { last_error = 183; return INVALID_HANDLE_VALUE; } usbexists = 1; usbsize = usboffset = 0; return USB; }
  last_error = 2; return INVALID_HANDLE_VALUE;
}
int ReadFile(HANDLE h, void *p, DWORD n, DWORD *got, void *ovl) { (void)ovl; assert(h == STORE); size_t remain = size - offset; if (n > remain) n = (DWORD)remain; memcpy(p, store + offset, n); offset += n; *got = n; return 1; }
int WriteFile(HANDLE h, const void *p, DWORD n, DWORD *put, void *ovl) { (void)ovl; if (failwrite) { *put = 0; return 0; } if (h == STORE) { assert(offset + n < sizeof store); memcpy(store + offset, p, n); offset += n; if (offset > size) size = offset; } else { assert(h == USB && usboffset + n < sizeof usb); memcpy(usb + usboffset, p, n); usboffset += n; usbsize = usboffset; } *put = n; return 1; }
DWORD GetFileSize(HANDLE h, DWORD *hi) { (void)hi; assert(h == STORE); return (DWORD)size; }
DWORD SetFilePointer(HANDLE h, LONG dist, LONG *hi, DWORD method) { (void)hi; assert(h == STORE && method == FILE_END && dist == 0); return (DWORD)(offset = size); }
int FlushFileBuffers(HANDLE h) { (void)h; return 1; } int CloseHandle(HANDLE h) { (void)h; return 1; }
int DeleteFileW(const wchar_t *p) { (void)p; usbexists = 0; return 1; }
int CreateDirectoryW(const wchar_t *p, void *s) { (void)p; (void)s; return 1; }
DWORD GetFileAttributesW(const wchar_t *p) { (void)p; return usbexists ? 0 : INVALID_FILE_ATTRIBUTES; }
DWORD GetLastError(void) { return last_error; }
HANDLE FindFirstFileW(const wchar_t *p, WIN32_FIND_DATAW *e) { (void)p; if (!usbpresent) return INVALID_HANDLE_VALUE; e->dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY; wcscpy(e->cFileName, L"UH1"); return FIND; }
int FindNextFileW(HANDLE h, WIN32_FIND_DATAW *e) { (void)h; (void)e; return 0; } int FindClose(HANDLE h) { (void)h; return 1; }
int host_thread(DWORD (*f)(void *), void *arg) { f(arg); return 1; }
#include "../../host/learn.c"

static void setbit(unsigned bit, int on) {
  unsigned char *b = bit < 320 ? &car_now[bit / 8] : &ext_now[bit / 8 - 40];
  if (on) *b |= (unsigned char)(1U << (bit % 8)); else *b &= (unsigned char)~(1U << (bit % 8));
}
/* Simulates an app restart: the in-memory state is cleared, the archive is read again. */
static void restart(void) {
  memset(snap, 0, sizeof snap); memset(have, 0, sizeof have); memset(mapped, 0, sizeof mapped);
  memset(map_bit, 0, sizeof map_bit); memset(map_value, 0, sizeof map_value);
  selected = count = choice = 0; damaged = 0; export_result = 0;
  learn_init();
}
static void live(void) { learn_live(car_now, ext_now, has_ext_now); }

int main(void) {
  learn_init();
  assert(get("learnRecords") == 0 && get("learnStep") == STEP_FIRST && get("learnDamaged") == 0);

  /* Driver door: first state (closed), second state (open). Bit 18 is the only change. */
  memset(car_now, 0, sizeof car_now); memset(ext_now, 0, sizeof ext_now);
  learn_select(0); learn_record_state(0);
  assert(get("learnMessage") == 1 && get("learnStep") == STEP_SECOND);
  setbit(18, 1); learn_record_state(1);
  assert(get("learnMessage") == 2 && get("learnStep") == STEP_TEST);
  assert(get("candidateCount") == 1 && get("candidateBit") == 18);

  /* Visual check: open reads 1 (open), closed reads 0 (closed). */
  live(); assert(get("liveState") == 1);
  setbit(18, 0); live(); assert(get("liveState") == 0);
  assert(get("state0") == -1); /* not mapped yet: "to map" */

  /* Another bit that changes with the door does not confirm this signal by itself. */
  learn_confirm(); assert(get("learnMessage") == 3 && get("learnStep") == STEP_MAPPED);
  assert(get("learnRecords") == 3 && get("candidateBit") == 18);
  setbit(18, 1); live(); assert(get("state0") == 1);
  setbit(18, 0); live(); assert(get("state0") == 0);

  /* Mapping is kept across a restart. */
  restart(); learn_select(0);
  assert(get("learnStep") == STEP_MAPPED && get("learnRecords") == 3 && get("learnDamaged") == 0);
  live(); assert(get("state0") == 0);
  learn_record_state(0); assert(get("learnMessage") == -4);

  /* Reset, then two identical states: no candidate, the page asks to repeat. */
  learn_reset(); assert(get("learnMessage") == 4 && get("learnStep") == STEP_FIRST);
  live(); assert(get("state0") == -1);
  learn_record_state(0); learn_record_state(1);
  assert(get("learnStep") == STEP_NO_CANDIDATE && get("candidateCount") == 0);

  /* A bit in the extension block is a candidate only when both states have the extension. */
  learn_select(1);
  learn_record_state(0);
  setbit(330, 1); learn_record_state(1);
  assert(get("candidateCount") == 1 && get("candidateBit") == 330 && get("learnStep") == STEP_TEST);
  learn_confirm(); assert(get("learnMessage") == 3);
  setbit(330, 0); live(); assert(get("state1") == 0);
  has_ext_now = 0; live(); assert(get("state1") == -1); /* extension not readable now */
  has_ext_now = 1;
  learn_reset();

  /* Fuel is data only: levels are recorded, no mapping or candidates. */
  learn_select(8); assert(get("learnStep") == STEP_FUEL);
  learn_record_level(30); assert(get("learnMessage") == 5);
  learn_record_level(150); assert(get("learnMessage") == -3);
  learn_record_level(-1); assert(get("learnMessage") == 5);
  learn_record_state(0); assert(get("learnMessage") == -2);

  /* USB export: new file, readable rows with names, final marker. */
  usbpresent = 0; learn_export(); learn_poll(); assert(get("learnExportStatus") == -1 && !usbexists); usbpresent = 1;
  learn_export(); learn_poll(); assert(get("learnExportStatus") == 2 && usbexists && usbsize > 0); usb[usbsize] = 0;
  assert(strstr((char *)usb, "schema,sequence,sensor,kind,level,extension,car_hex,extension_hex,bit,value\r\n"));
  assert(strstr((char *)usb, "2,0,driver_door,state_a,,1,"));
  assert(strstr((char *)usb, "driver_door,confirm,,0,,,18,0\r\n"));
  assert(strstr((char *)usb, "passenger_door,confirm,,0,,,330,0\r\n"));
  assert(strstr((char *)usb, "fuel,level,30,1,"));
  assert(strstr((char *)usb, "driver_door,reset,,0,,,,\r\n"));
  assert(strstr((char *)usb, "#end,"));
  const char *path = getenv("SENSUS_TEST_EXPORT");
  if (path) { FILE *f = fopen(path, "wb"); assert(f && fwrite(usb, 1, usbsize, f) == usbsize); fclose(f); }

  /* Damaged archive: writing is blocked and the file is kept. */
  store[12] ^= 1; restart(); assert(get("learnDamaged") == 1);
  size_t old = size; learn_record_state(0);
  assert(size == old && get("learnMessage") == -2);
  puts("PASS learn: two-state recording, live check, confirmation, restart, reset, extension bits, fuel data, USB export, corrupted archive");
  return 0;
}
