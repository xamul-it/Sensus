/* wheel.c - holding the voice button on the steering wheel starts the phone's assistant, as with the car's own Android Auto.
 *
 * The unit offers that button to no app: it goes to HMIManager. That one calls notifyKeyEvent(3, type) of the car's own AndroidAuto.exe each
 * time, whether a phone is connected there or not: type 0 when the button goes down, 1 after 800 ms, 2 when it is let go. The calls to a program lie
 * in a named memory that keeps the last one until the next. We only read it, so nobody loses a call: no waiting on the events, no locks, no writing.
 *
 * Both memories begin with their size, 4 bytes that the unit's NProcSharedMemory puts before what it hands out; the places below count from behind it.
 * UI_FUNCDB_SHAREDINFO_MEMORY: +0x80 number of programs, +0x88 + 128 * i the name of number i, "ANDROIDAUTO"
 * UI_FUNCDB_QUEUE_FUNCTION_ii: room, bytes written, bytes read, state, then from +0x10 on the function and its arguments, 4 bytes each */
#include "unit.h"
#define PROGRAMS 40
#define KEY_CALL 0x00210002u                           /* service 0x21, Android Auto, function 2: notifyKeyEvent(key, type) */
#define KEY_VOICE 3
enum { PRESSED, HELD, RELEASED };

static const volatile u32 *shared(const wchar_t *name, HANDLE *h)      /* 0 if nobody has made it yet */
{
  *h = CreateFileMappingW(INVALID_HANDLE_VALUE, 0, 4 /* PAGE_READWRITE, as the unit's own do */, 0, 0x100, name);
  if (!*h) return 0;
  const volatile u32 *p = GetLastError() == 183 /* ERROR_ALREADY_EXISTS */ ? MapViewOfFile(*h, 4 /* FILE_MAP_READ */, 0, 0, 0) : 0;
  if (!p) { CloseHandle(*h); *h = 0; }
  return p ? p + 1 : 0;                                /* behind the size */
}

static int number(const volatile u32 *info)            /* of the car's own Android Auto; the last one, should it have been started again */
{
  static const char name[] = "ANDROIDAUTO";
  int n = (int)info[0x80 / 4];
  for (int i = (n < 0 || n > PROGRAMS ? PROGRAMS : n) - 1; i >= 0; i--) {
    const volatile WORD *w = (const volatile WORD *)info + (0x88 + 128 * i) / 2;
    u32 k = 0;
    while (k < sizeof name && w[k] == (WORD)name[k]) k++;
    if (k == sizeof name) return i;
  }
  return -1;
}

static void names(const volatile u32 *info)            /* for the log: who is in the list, if the one we look for is not */
{
  char t[400] = "";
  int n = (int)info[0x80 / 4], o = 0;
  for (int i = 0; i < n && i < PROGRAMS && o < 370; i++) {
    const volatile WORD *w = (const volatile WORD *)info + (0x88 + 128 * i) / 2;
    if (o) t[o++] = ' ';
    for (int k = 0; k < 24 && w[k] && o < 395; k++) t[o++] = w[k] > 32 && w[k] < 127 ? (char)w[k] : '?';
  }
  t[o] = 0;
  LOG("[wheel] a list of %u bytes with %d programs: %s", info[-1], n, t);
}

static DWORD wheel_thread(void *unused)
{
  static const char *const what[] = { "pressed", "held", "let go" };
  const volatile u32 *info = 0, *call = 0;
  HANDLE hi = 0, hc = 0;
  int id = -1, told = 0, listed = 0;
  u32 type = 9, before = 9, down = 0, seen = 0, same = 0, last = 0, calls = 0;
  (void)unused;
  Sleep(2000);
  for (u32 i = 0; ; i++) {
    if (i % 1000 == 0 || !call) {
      if (!info) info = shared(L"UI_FUNCDB_SHAREDINFO_MEMORY", &hi);
      int now = info ? number(info) : -1;
      if (now != id || !call) {
        wchar_t name[48];
        if (call) { UnmapViewOfFile((void *)(call - 1)); CloseHandle(hc); call = 0; }
        id = now;
        wsprintfW(name, L"UI_FUNCDB_QUEUE_FUNCTION_%02d", id);
        if (id >= 0) call = shared(name, &hc);
        if (call) { type = before = call[4] == KEY_CALL && call[5] == KEY_VOICE ? call[6] : 9; LOG("[wheel] the voice button can be heard, program %d of %d", id, (int)info[0x80 / 4]); }
        else if (!told++) LOG("[wheel] the voice button cannot be heard yet: %s", !info ? "no list of programs" : id < 0 ? "the car's own Android Auto is not in it" : "it has no calls");
        if (!call && info && !listed) { listed = 1; names(info); }
      }
      if (!call) { Sleep(2000); continue; }
    }
    u32 f = call[4];
    if (f != last && calls < 80) { calls++; LOGD("[wheel] the car calls %x", f); }     /* which calls come at all: only their numbers */
    last = f;
    u32 t = call[4] == KEY_CALL && call[5] == KEY_VOICE ? call[6] : 9;
    if (down && GetTickCount() - down > 2000) down = 0;
    same = t == before ? same + 1 : 0;
    /* Read twice the same: a call is written word by word over the one before it. A hold whose press was not seen, as another call came right after
     * it, has to stand for longer. */
    if (t != type && same >= (t == HELD && !down ? 4u : 1u)) {
      type = t;
      if (t <= RELEASED && seen++ < 60) LOG("[wheel] the voice button is %s", what[t]);
      if (t == PRESSED) down = GetTickCount() | 1;
      else if (t == HELD && (!down || GetTickCount() - down > 500)) {
        if (!down) LOG("[wheel] its press was not seen");
        int r = session_voice();
        LOG("[wheel] %s", r > 0 ? "the phone is asked to listen" : r < 0 ? "the phone listens already" : "no phone is connected");
        down = 0;
      }
      else if (t == RELEASED) down = 0;
    }
    before = t;
    Sleep(down ? 1 : 2);                               /* the next call can follow within milliseconds, and nothing keeps the one before it */
  }
  return 0;
}
void wheel_start(void) { thread_start("wheel", wheel_thread, 0, 0, 120); }
