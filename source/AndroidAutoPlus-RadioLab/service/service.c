/* service.c - AAProdigyService.exe: what is there from the start of the car on, long before the tile is opened.
 *
 * The app itself runs only while its tile has been opened. Until then the car's own Android Auto gets every phone, also one that is plugged in
 * while the car starts, and with its auto-launch on it then comes to the screen. This program keeps it from the phone in the meantime, in the
 * way the app does it (src/usb.c): the driver's events wake one listener only, the most urgent one, and the car's app begins when it hears
 * AOA_DEVICEATTACH_EVENT. It never hears it, so it never has a session, and without one it does not ask for the screen.
 *
 * A phone that the car's app has already, because it was quicker at the start of the car, is reset once, as the app does it when it is opened:
 * to the car's app that is a phone being unplugged. A small file is written before that and taken away a minute later; found at the next start,
 * it is not done again (take_over = 2 dares it).
 *
 * Nothing of the phone is read here. It waits as an accessory until the app is opened; the event "AAProdigy_held" tells the app that the
 * car's app has not had it, so it needs no reset. While the app runs ("AAProdigy_view" exists) this program only waits.
 *
 * By itself only on an IHU 3.0, where it was made for: from_car_start = 1 turns it on elsewhere, 2 off everywhere, and take_over = 0 as well.
 * Nothing of the car is changed, and nothing is ended: with the app uninstalled, or the setting off, the car's own Android Auto is as before.
 *
 * QtArbiter starts a service with the package's ID and expects a Qt application that runs until it is asked to leave. */
#include <ihu/ihu.h>
#include "util.h"
#include "../ihu/thread.h"
#include "../src/labmanifest.h"

enum { CONNECTED = 0x80002024u, RESET = 0x00222008u, ROUND = 250 };
static wchar_t data[300], pkg[260];                     /* pkg: the package folder, with its \\ */
static HANDLE aoa = INVALID_HANDLE_VALUE, events[3], held, ours, burnt;    /* burnt: set when an earlier reset has gone wrong */
static int take_over = 1, from_car_start;

/* ---- the log: data\logs\view-service.log, which the app copies to a stick with its own; a few lines per drive; begun anew when it has grown ---- */
static void say(const char *f, ...)
{
  static char line[300];
  wchar_t w[340];
  DWORD put;
  va_list ap;
  int n = fmt(line, 16, "%9u  ", GetTickCount());
  va_start(ap, f);
  n += fmt_v(line + n, (int)sizeof line - n - 2, f, ap);
  va_end(ap);
  line[n++] = '\r'; line[n++] = '\n';
  wsprintfW(w, L"%slogs\\view-service.log", data);
  HANDLE h = CreateFileW(w, GENERIC_WRITE, FILE_SHARE_READ, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (h == INVALID_HANDLE_VALUE) return;
  if (GetFileSize(h, 0) > 200000) { CloseHandle(h); h = CreateFileW(w, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0); if (h == INVALID_HANDLE_VALUE) return; }
  SetFilePointer(h, 0, 0, FILE_END);
  WriteFile(h, line, (DWORD)n, &put, 0);
  CloseHandle(h);
}

/* ---- the two settings that count here, read anew before every phone ---- */
static int setting(const char *t, DWORD n, const char *name, int otherwise)
{
  for (DWORD i = 0; i < n; ) {
    DWORD k = 0;
    while (i < n && (t[i] == ' ' || t[i] == '\t')) i++;
    while (name[k] && i + k < n && t[i + k] == name[k]) k++;
    if (!name[k]) {
      DWORD j = i + k;
      while (j < n && (t[j] == ' ' || t[j] == '\t')) j++;
      if (j + 1 < n && t[j] == '=') { j++; while (j < n && (t[j] == ' ' || t[j] == '\t')) j++; if (j < n && t[j] >= '0' && t[j] <= '9') otherwise = t[j] - '0'; }
    }
    while (i < n && t[i] != '\n') i++;
    i++;
  }
  return otherwise;
}
static void settings_read(void)
{
  wchar_t w[320];
  DWORD n = 0;
  wsprintfW(w, L"%ssettings.txt", data);
  char *t = ihu_file_exists(w) ? ihu_read_file(w, &n) : 0;
  take_over = 1; from_car_start = 0;
  if (!t) return;
  take_over = setting(t, n, "take_over", 1);
  from_car_start = setting(t, n, "from_car_start", 0);
  ihu_free(t);
}

static int unit_30(void)                               /* as src/video.c tells them apart */
{
  static int known = -1;
  if (known < 0) { HANDLE h = LoadLibraryW(L"libomxr_core.dll"); known = !h; if (h) FreeLibrary(h); }
  return known;
}
static int wanted(void) { return take_over && from_car_start != 2 && (from_car_start == 1 || unit_30()); }

static int connected(void) { DWORD v = 0, got = 0; return aoa != INVALID_HANDLE_VALUE && DeviceIoControl(aoa, CONNECTED, 0, 0, &v, 4, &got, 0) && v == 1; }
static int view_runs(void)
{
  SetLastError(0);
  HANDLE h = CreateEventW(0, 1, 0, L"AAProdigy_view");
  int there = h && GetLastError() == 183;
  if (h) CloseHandle(h);
  return there;
}

/* ---- the Audio category: the app asks (data\\category-next, one digit); once the app has closed, this writes it into
 * ManifestFile.ini in place, checks it, and says what happened in view-service.log ---- */
static int category_write(int value)
{
  wchar_t path[320];
  DWORD n = 0, got = 0, put = 0;
  unsigned char current[2], digit;
  wsprintfW(path, L"%sapp\\ManifestFile.ini", pkg);   /* the app's folder is app\\ under the package folder */
  unsigned char *p = (unsigned char *)ihu_read_file(path, &n);
  int found = lab_category_offset(p, n);
  if (found < 0) { if (p) ihu_free(p); return 0; }
  DWORD pos = (DWORD)found;
  digit = (unsigned char)('0' + value);
  HANDLE h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  if (h == INVALID_HANDLE_VALUE) { ihu_free(p); return 0; }
  int ok = GetFileSize(h, 0) == n && SetFilePointer(h, (LONG)pos, 0, FILE_BEGIN) == pos &&
           ReadFile(h, current, 2, &got, 0) && got == 2 && current[0] == p[pos] && current[1] == 0;
  if (ok && current[0] != digit) {
    ok = SetFilePointer(h, (LONG)pos, 0, FILE_BEGIN) == pos && WriteFile(h, &digit, 1, &put, 0) && put == 1 && FlushFileBuffers(h);
    if (ok) { got = 0; ok = SetFilePointer(h, (LONG)pos, 0, FILE_BEGIN) == pos && ReadFile(h, current, 2, &got, 0) && got == 2 && current[0] == digit && current[1] == 0; }
  }
  CloseHandle(h);
  ihu_free(p);
  return ok;
}

static void category_apply(void)
{
  wchar_t w[320];
  DWORD n = 0;
  char *t;
  int value = -1;
  wsprintfW(w, L"%scategory-next", data);
  if (!ihu_file_exists(w)) return;
  t = ihu_read_file(w, &n);
  DeleteFileW(w);                                     /* one try only: a failed write is logged, not retried forever */
  if (t && n >= 1 && t[0] >= '0' && t[0] <= '3') value = t[0] - '0';
  if (t) ihu_free(t);
  if (value < 0) { say("category request not understood"); return; }
  say("the app asked for category %d: %s", value, category_write(value) ? "written to ManifestFile.ini" : "NOT written");
}

/* while the app is closed: apply what it asked for */
static DWORD category_keeper(void *unused)
{
  (void)unused;
  for (;;) {
    Sleep(2000);
    if (!view_runs()) category_apply();
  }
  return 0;
}

static int went_wrong(void)                            /* a reset, here or in the app, after which that program had no time to say that all is well */
{
  wchar_t w[320];
  wsprintfW(w, L"%sservice.try", data);
  if (ihu_file_exists(w)) return 1;
  wsprintfW(w, L"%stakeover.try", data);
  return ihu_file_exists(w);
}

/* ---- a phone the car's own Android Auto had before this program was there ---- */
static u32 reset_at;
static void mark(int on)
{
  wchar_t w[320];
  DWORD put;
  wsprintfW(w, L"%sservice.try", data);
  if (!on) { DeleteFileW(w); return; }
  HANDLE h = CreateFileW(w, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | 0x80000000u, 0);     /* FILE_FLAG_WRITE_THROUGH */
  if (h == INVALID_HANDLE_VALUE) return;
  WriteFile(h, "1", 1, &put, 0);
  FlushFileBuffers(h);
  CloseHandle(h);
}
static void take_from_car(void)
{
  DWORD one = 1, got = 0;
  if (!WaitForSingleObject(burnt, 0)) { say("the car's own Android Auto has the phone. The last time one was taken from it, the program ended within a minute: it is left to the car"); return; }
  mark(1);
  int r = DeviceIoControl(aoa, RESET, &one, 4, 0, 0, &got, 0);
  reset_at = GetTickCount() | 1;
  say("the car's own Android Auto had the phone before this program was there: reset of the accessory, once: %d, error %u", r, GetLastError());
}

static DWORD keeper(void *unused)
{
  int was_on = -1, with_view = 0, first = 1;
  u32 kept = 0, tried = 0;
  (void)unused;
  for (;;) {
    if (reset_at && GetTickCount() - reset_at > 60000) { reset_at = 0; mark(0); }
    if (!connected()) { if (held) ResetEvent(held); settings_read(); }     /* no phone: what is set counts for the next one */
    int on = wanted();
    if (on != was_on) { was_on = on; say("the car's own Android Auto is %s (take_over %d, from_car_start %d, IHU 3.0: %d)", on ? "kept from the phone while the app is closed" : "left alone", take_over, from_car_start, unit_30()); }
    if (!on) { Sleep(1000); continue; }
    if (aoa == INVALID_HANDLE_VALUE) {
      aoa = CreateFileW(L"AOA1:", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
      if (aoa == INVALID_HANDLE_VALUE) { if (!tried++) say("the driver AOA1: cannot be opened, error %u: nothing is done", GetLastError()); Sleep(2000); continue; }
    }
    if (!events[0]) {
      events[0] = CreateEventW(0, 0, 0, L"AOA_DEVICEATTACH_EVENT"); events[1] = CreateEventW(0, 0, 0, L"AOA_DATA_RECV_EVENT"); events[2] = CreateEventW(0, 0, 0, L"AOA_AOAPCMD_COMPLETE_EVENT");
      held = CreateEventW(0, 1, 0, L"AAProdigy_held");
      if (!events[0] || !events[1] || !events[2] || !held) { say("the driver's events cannot be opened, error %u: nothing is done", GetLastError()); return 0; }
    }
    if (view_runs()) {                                 /* the app keeps the car's own out itself, and counts what it hears */
      if (!with_view) say("the app is open: left to it");
      with_view = 1; first = 0;
      Sleep(ROUND);
      continue;
    }
    if (with_view) {
      with_view = 0;
      if (connected() && ours && !WaitForSingleObject(ours, 0)) SetEvent(held);     /* it was the app's, and stays out of the car's reach */
      say("the app has gone: the car's own Android Auto is kept from the phone here again; a phone is %s", connected() ? "there" : "not there");
    }
    if (first) { first = 0; if (connected()) take_from_car(); }
    DWORD k = WaitForMultipleObjects(3, events, 0, ROUND);
    if (k == 0) { SetEvent(held); kept++; say("a phone has become an accessory, and the car's own Android Auto was not told: %u so far. It waits for the app to be opened", kept); }
    else if (k > 2 && k != WAIT_TIMEOUT) Sleep(1000);
  }
}

/* ---- the start: Qt's, by name, as nothing else of Qt is needed ---- */
static struct { void *(*app)(void *, int *, char **, int); void (*app_end)(void *); int (*exec)(void); } qt;
static int qt_load(void)
{
  static const wchar_t *const names[3] = { L"??0QCoreApplication@@QAA@AAHPAPADH@Z", L"??1QCoreApplication@@UAA@XZ", L"?exec@QCoreApplication@@SAHXZ" };
  HANDLE dll = LoadLibraryW(L"Qt5Core.dll");
  void **f = (void **)&qt;
  for (int i = 0; dll && i < 3; i++) if (!(f[i] = GetProcAddressW(dll, names[i]))) return 0;
  return dll != 0;
}

int ihu_main(void)
{
  static u32 app[16] __attribute__((aligned(8)));
  static char *argv[18], text[1024];
  static wchar_t me[260];
  static int argc = 1;
  int n = (int)GetModuleFileNameW(0, me, 259), o = 0;
  for (int i = 0; i < n && o < 300; i++) text[o++] = me[i] < 127 ? (char)me[i] : '?';
  text[o++] = 0;
  argv[0] = text;
  for (const wchar_t *c = ihu_cmdline; c && *c && argc < 16 && o < 1000; ) {     /* Windows CE leaves the program's name out: see src/args.h */
    while (*c == ' ') c++;
    if (!*c) break;
    argv[argc++] = text + o;
    while (*c && *c != ' ' && o < 1000) text[o++] = *c < 127 ? (char)*c : '?', c++;
    text[o++] = 0;
  }
  while (n > 0 && me[n - 1] != L'\\') n--;             /* ...\app\ */
  if (n > 0) n--;
  while (n > 0 && me[n - 1] != L'\\') n--;
  me[n] = 0;
  wsprintfW(pkg, L"%s", me);
  wsprintfW(data, L"%sdata", me);
  CreateDirectoryW(data, 0);
  wsprintfW(data, L"%sdata\\logs", me);
  CreateDirectoryW(data, 0);
  wsprintfW(data, L"%sdata\\", me);
  SetLastError(0);
  HANDLE one = CreateMutexW(0, 0, L"AAProdigy_service");
  if (one && GetLastError() == 183) return 0;          /* it runs already */
  ours = CreateEventW(0, 1, 0, L"AAProdigy_ours"); burnt = CreateEventW(0, 1, 0, L"AAProdigy_burnt");
  if (went_wrong() && burnt) SetEvent(burnt);          /* before the app can start: it does not try either then */
  say("the service of Android Auto+ " APP_VERSION " has started, %d arguments", argc - 1);
  if (!qt_load()) { say("Qt5Core.dll does not have what a service needs: nothing is done"); return 1; }
  qt.app(app, &argc, argv, 0x050100);
  DWORD id = 0;
  HANDLE th = ihu_thread(0x10000, keeper, 0, 0x10000 /* STACK_SIZE_PARAM_IS_A_RESERVATION */, &id);
  int (*urgent)(HANDLE, int) = GetProcAddressW(LoadLibraryW(L"coredll.dll"), L"CeSetThreadPriority");
  if (th && urgent) urgent(th, 100);                   /* as the app's listener: before the car's own */
  DWORD cid = 0;
  ihu_thread(0x10000, category_keeper, 0, 0x10000, &cid);
  int r = qt.exec();
  if (reset_at) mark(0);                               /* in good order */
  say("asked to leave: %d", r);
  return r;
}
