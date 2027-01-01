/* usb.c - the cable: finds the phone, has the unit's driver put it into accessory mode, and moves the bytes.
 *
 * The driver is the unit's own, aoap.dll, device "AOA1:"; more than one program may open it. What it does was read out of it:
 * REGISTER tells it a phone (maker's number and serial); the next time that phone appears on the bus the driver asks it to become an
 * accessory. A phone that is already there has to be reset for that. ReadFile gives what is there as soon as it is at least the
 * "return size", or nothing after the timeout; WriteFile takes 16 kB at most.
 *
 * Where a phone is found: the unit's catch-all driver UsbDummyClient.dll makes a device "DUM0:", "DUM1:", ... for everything on the bus that no other
 * driver wants. It tells the maker's number and the serial, and resets the port. (The events of NDeviceLib.dll come from the same place, but
 * only reach programs that have signed up with the unit's NEventWatcher; this one has not, and never got any.)
 *
 * The car's own Android Auto begins when the driver sets AOA_DEVICEATTACH_EVENT and reads when it sets AOA_DATA_RECV_EVENT. Each wakes one
 * listener only, the most urgent one. While this app is open that is keep_car_out() below, so the car's app does not begin; two programs that
 * read from one phone take each other's bytes. The two DETACH events are left to it, so it always knows when a phone has gone.
 *
 * It does two more things to a phone that it did not connect itself. When it sees the phone go, and a port reset looks like that, it empties the
 * driver's list of phones, and the driver then leaves the phone alone when it comes back: await_accessory() puts it on the list again. And when it hears
 * AOA_AOAPCMD_COMPLETE_EVENT but no ATTACH after it, it disconnects the phone some seconds later: that event is heard here as well.
 *
 * The driver looks at the socket first (CheckSupportPort, a list in the registry), and says nothing of a phone in another one: no event, no answer. In a
 * car with two sockets Android Auto works in the one with the white frame only. Such a phone is "mute" here, and any other one goes before it. */
#include "unit.h"

enum { REGISTER = 0x80002000u, RESULT = 0x80002008u, REGISTERED_COUNT = 0x80002010u, REGISTERED = 0x80002014u, WRITE_TIMEOUT = 0x80002018u, READ_TIMEOUT = 0x8000201Cu,
       READ_RETURN = 0x80002020u, CONNECTED = 0x80002024u, SOCKET = 0x00222004u, RESET_PORT = 0x00222008u, DEVICE_INFO = 0x0022200Cu, INFO_SIZE = 0x352 };
typedef struct { DWORD type; WORD flags, vendor, product, language; wchar_t maker[128], name[128], serial[128]; } aoap_device;
typedef char size_check[sizeof(aoap_device) == 0x30C ? 1 : -1];

static HANDLE aoa = INVALID_HANDLE_VALUE, wake, car_events[3];
static aoap_device phone;                              /* what the driver was last told of; vendor 0: nothing yet */
static volatile int answer = -1;                       /* the driver's word on the last switch-over: 0 done, others are its errors, -1 none yet */
static volatile u32 attached, kept;                    /* how often the driver has told this app, and not the car's, of a phone and of its data */
static volatile int again, session_live, by_air, writing;     /* by_air: the session is on Wi-Fi (net.c) */

static int control(DWORD code, void *in, DWORD in_n, void *out, DWORD out_n, DWORD *got)
{
  DWORD g = 0;
  SetLastError(0);
  int ok = DeviceIoControl(aoa, code, in, in_n, out, out_n, &g, 0);
  if (got) *got = g;
  return ok;
}
static int cable(void) { DWORD v = 0; return aoa != INVALID_HANDLE_VALUE && control(CONNECTED, 0, 0, &v, 4, 0) && v == 1; }

static int open_driver(void)
{
  static int told;
  if (aoa != INVALID_HANDLE_VALUE) return 1;
  aoa = CreateFileW(L"AOA1:", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
  if (aoa == INVALID_HANDLE_VALUE) {
    if (!told++) LOGE("[usb] the driver AOA1: cannot be opened, error %u. Without it no phone can be reached by cable", GetLastError());
    return 0;
  }
  LOG("[usb] the driver AOA1: is open");
  return 1;
}

/* which phones the driver has been told about already, by us or by the car's own app */
static int registered(aoap_device *list, int most)
{
  WORD n[4] = { 0 };
  DWORD all = 0x400, got = 0;
  if (!control(REGISTERED_COUNT, 0, 0, n, 8, 0)) { LOGE("[usb] the driver does not tell its phones, error %u", GetLastError()); return 0; }
  LOGD("[usb] phones the driver knows: %d of %d, earlier ones %d", n[0], n[1], n[2]);
  if (!n[0]) return 0;
  if (!control(REGISTERED, &all, 4, list, (DWORD)most * sizeof *list, &got)) { LOGE("[usb] nor which, error %u", GetLastError()); return 0; }
  int k = (int)(got / sizeof *list);
  for (int i = 0; i < k; i++) LOGD("[usb]   type %x flags %x vendor %04x product %04x", list[i].type, list[i].flags, list[i].vendor, list[i].product);
  return k;
}

/* ---- the car's own Android Auto is kept away from the phone while this app is open ---- */
static DWORD keep_car_out(void *unused)
{
  (void)unused;
  for (;;) {
    while (!g_set.take_over) Sleep(500);               /* switched off by a stick's settings: the car's own app hears of the next phone again */
    DWORD k = WaitForMultipleObjects(3, car_events, 0, 1000);
    if (k == 0) attached++;
    else if (k == 1) kept++;
    else if (k == 2) {
      static aoap_device r;
      DWORD got = 0;
      if (control(RESULT, 0, 0, &r, sizeof r, &got)) { answer = (int)r.type; LOG("[usb] the driver has asked the phone to switch over: answer %d (0 is good), vendor %04x product %04x", r.type, r.vendor, r.product); }
      else LOG("[usb] the driver has asked the phone to switch over, but does not tell how it went, error %u", GetLastError());
    }
    else if (k != WAIT_TIMEOUT) Sleep(1000);
  }
}
static void keep_car_out_start(void)
{
  static int done;
  if (done || !g_set.take_over) return;
  done = 1;
  car_events[0] = CreateEventW(0, 0, 0, L"AOA_DEVICEATTACH_EVENT");
  DWORD a = GetLastError();
  car_events[1] = CreateEventW(0, 0, 0, L"AOA_DATA_RECV_EVENT");
  DWORD b = GetLastError();
  car_events[2] = CreateEventW(0, 0, 0, L"AOA_AOAPCMD_COMPLETE_EVENT");
  if (!car_events[0] || !car_events[1] || !car_events[2]) { LOGE("[usb] the driver's events cannot be opened, errors %u %u: the car's own Android Auto may take the phone", a, b); return; }
  LOG("[usb] the driver's events are heard here first from now on (%u %u, 183 is good)", a, b);
  thread_start("keep car out", keep_car_out, 0, 0, 100);
}

/* While the app is closed its service (service/service.c) listens in its place, if it runs. It sets this event when it has kept a phone from
 * the car's app: that one is an accessory already, and was never the car's. Each such phone is told once. */
static HANDLE held_event;
static int held_by_service(void)
{
  if (!held_event || WaitForSingleObject(held_event, 0) != WAIT_OBJECT_0) return 0;
  ResetEvent(held_event);
  return 1;
}

/* ---- what is plugged in ---- */
typedef struct { int there, at; WORD vendor, product; wchar_t serial[128]; } plugged;

#define HINT "If the car has another USB socket, try that one: often only one of them does Android Auto."
static volatile int stuck;                             /* the session ended because the phone took nothing any more */
static wchar_t mute[128];                              /* the serial number of a phone that the driver did not react to */

static int is_mute(const wchar_t *serial) { return mute[0] && !memcmp(serial, mute, sizeof mute); }

static HANDLE open_dummy(int i)
{
  wchar_t name[8] = L"DUM0:";
  name[3] = (wchar_t)('0' + i);
  return CreateFileW(name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
}

static void look(plugged *p)                           /* the first device that may be a phone: best one with a serial number that is not mute, then a mute one */
{
  static BYTE info[INFO_SIZE + 2];
  static u32 told;                                     /* each place is written to the log once */
  int best = -1;
  memset(p, 0, sizeof *p);
  for (int i = 0; i < 10; i++) {
    HANDLE h = open_dummy(i);
    if (h == INVALID_HANDLE_VALUE) { told &= ~(1u << i); continue; }
    DWORD got = 0;
    memset(info, 0, sizeof info);
    SetLastError(0);
    int ok = DeviceIoControl(h, DEVICE_INFO, 0, 0, info, INFO_SIZE, &got, 0);
    DWORD e = GetLastError();
    wchar_t socket[33] = { 0 };
    if (!(told >> i & 1)) DeviceIoControl(h, SOCKET, 0, 0, socket, 0x40, &got, 0);
    CloseHandle(h);
    WORD vendor, product;
    memcpy(&vendor, info + 0x42, 2); memcpy(&product, info + 0x44, 2);
    int serial = info[0x252] || info[0x253];
    if (!(told >> i & 1)) {
      told |= 1u << i;
      if (ok) LOG("[usb] DUM%d: vendor %04x product %04x, %d interface(s), class %02x, language %04x, serial number %s, socket %S", i, vendor, product, info[0x4C], info[0x48], info[0x50] | info[0x51] << 8, serial ? "yes" : "none", socket);
      else LOGE("[usb] DUM%d: does not say what it is, error %u", i, e);
    }
    if (!ok || !vendor || vendor == 0x0424 || vendor == 0x1E3A) continue;      /* the last two: the car's own hubs */
    wchar_t number[128];
    memcpy(number, info + 0x252, 254); number[127] = 0;
    int good = !serial ? 0 : is_mute(number) ? 1 : 2;
    if (good <= best) continue;
    best = good;
    p->there = 1; p->at = i; p->vendor = vendor; p->product = product;
    memcpy(p->serial, number, sizeof number);
  }
}
static int same(const plugged *a, const plugged *b) { return a->there == b->there && a->vendor == b->vendor && a->product == b->product && !memcmp(a->serial, b->serial, sizeof a->serial); }

static int reset_port(const plugged *p)
{
  DWORD one = 1, got = 0;
  HANDLE h = open_dummy(p->at);
  if (h == INVALID_HANDLE_VALUE) return 0;
  SetLastError(0);
  int ok = DeviceIoControl(h, RESET_PORT, &one, 4, 0, 0, &got, 0);
  DWORD e = GetLastError();
  CloseHandle(h);
  SetLastError(e);
  return ok;
}

/* nothing found: what does the unit have at all? The names of its devices, for the log; a phone may sit behind another driver than expected */
static void list_devices(void)
{
  typedef struct { DWORD size; HANDLE device, parent; wchar_t name[6], key[260], full[260], bus[260]; } device_info;
  static device_info d;
  static char line[700];
  HANDLE dll = dll_load("coredll.dll");
  HANDLE (*first)(int, const void *, device_info *) = dll_function(dll, "FindFirstDevice");
  int (*next)(HANDLE, device_info *) = dll_function(dll, "FindNextDevice"), (*end)(HANDLE) = dll_function(dll, "FindClose");
  if (!first || !next || !end) return;
  memset(&d, 0, sizeof d);
  d.size = sizeof d;
  HANDLE h = first(0, L"*", &d);
  if (h == INVALID_HANDLE_VALUE) { LOG("[usb] the unit does not list its devices, error %u", GetLastError()); return; }
  int at = 0, n = 0;
  do {
    n++;
    for (int i = 0; i < 5 && d.name[i] && at < (int)sizeof line - 8; i++) line[at++] = d.name[i] < 127 ? (char)d.name[i] : '?';
    if (at < (int)sizeof line - 8) line[at++] = ' ';
    memset(&d, 0, sizeof d);
    d.size = sizeof d;
  } while (n < 200 && next(h, &d));
  end(h);
  line[at] = 0;
  LOG("[usb] the unit's %d devices: %s", n, line);
}

/* how many phones are on the driver's list; -1: it does not say */
static int listed_now(void) { WORD n[4] = { 0 }; return control(REGISTERED_COUNT, 0, 0, n, 8, 0) ? n[0] : -1; }

/* after a reset: waits until the phone is back as an accessory, and keeps it on the driver's list until then. 0: it is not, or it is back as it was */
static int await_accessory(u32 ms, const plugged *p)
{
  u32 start = GetTickCount(), t, looked = 0, gone = 0;
  int again_listed = 0;
  while ((t = GetTickCount() - start) < ms) {
    if (cable()) { LOG("[usb] the phone is an accessory now, after %u ms; put on the driver's list again %d times", t, again_listed); return 1; }
    if (phone.vendor && listed_now() == 0) {           /* the car's app has emptied it; there are only some 100 ms until the phone is back */
      int ok = control(REGISTER, &phone, sizeof phone, 0, 0, 0);
      DWORD e = GetLastError();
      if (!again_listed++ || !ok) LOG("[usb] the driver's list was emptied after %u ms: the phone is on it again: %s, error %u", t, ok ? "ok" : "REFUSED", e);
    }
    if (p && t - looked >= 250) {
      plugged q;
      looked = t;
      look(&q);
      if (!q.there) gone = t + 1;
      else if (gone && t > gone + 1500) break;         /* it has been away and is an ordinary device again */
    }
    Sleep(t < 5000 ? 5 : 50);
  }
  LOG("[usb] not an accessory after %u ms: the phone %s, put on the driver's list again %d times, the driver's answer %d", t, !p ? "is away" : gone ? "went and may be back" : "never went", again_listed, answer);
  return 0;
}

static int put_into_accessory_mode(const plugged *p)
{
  memset(&phone, 0, sizeof phone);
  phone.type = 0x100; phone.flags = 0x11; phone.vendor = p->vendor; phone.language = 0x409;
  memcpy(phone.serial, p->serial, sizeof phone.serial);
  for (int i = 1; i <= 3; i++) {
    ui_link(0, "Phone found", i == 1 ? "Asking it for Android Auto ..." : is_mute(p->serial) ? "No answer yet. " HINT : "Asking it for Android Auto once more ...");
    answer = -1;
    int ok = control(REGISTER, &phone, sizeof phone, 0, 0, 0);
    DWORD e = GetLastError();
    LOG("[usb] try %d: telling the driver about the phone: %s, error %u%s; %d on its list", i, ok ? "ok" : "REFUSED", e, e == 0x4B0 ? " (this maker is on the driver's list of exceptions)" : "", listed_now());
    if (!ok) return 0;
    if (cable()) return 1;
    plugged q;
    look(&q);
    if (!same(&q, p)) return 0;                        /* it is another device, or gone: judged anew */
    int r = reset_port(&q);
    LOG("[usb] reset of the phone's port (DUM%d:): %d, error %u", q.at, r, GetLastError());
    if (await_accessory(9000, p)) { mute[0] = 0; return 1; }
    LOGE("[usb] the phone has not become an accessory");
    if (answer == -1) {
      LOG("[usb] the driver has not even asked it: is it in the other USB socket? Another phone goes before it from now on");
      memcpy(mute, p->serial, sizeof mute);
      look(&q);
      if (!same(&q, p)) return 0;
    }
  }
  return 0;
}

/* ---- the black box: the last transfers stay in memory, and are written down when a connection ends ----
 * Sizes, times and the first bytes, which are the head of a frame or encrypted: nothing of what the phone says can be read from it. */
#define BOX 96
static struct { u32 at, took, n; char what; u8 head[6]; } box[BOX];
static u32 box_n;
static lock box_lk;
static struct { u32 reads, most, gap, empty, failed, feed, writes, wrote, slowest, refused; } tally;      /* of the last five seconds */
static volatile u32 write_at;                          /* since when the driver has had a write of ours, 0: it has none */
static volatile u32 wrote_at;                          /* when the last one went through */

static void box_put(char what, u32 at, u32 took, u32 n, const u8 *p)
{
  lock_in(&box_lk);
  u32 i = box_n++ % BOX;
  box[i].at = at; box[i].took = took; box[i].n = n; box[i].what = what;
  for (u32 k = 0; k < 6; k++) box[i].head[k] = p && k < n ? p[k] : 0;
  if (what == '>') { tally.writes++; tally.wrote += n; if (took > tally.slowest) tally.slowest = took; }
  if (what == '!') tally.refused++;
  lock_out(&box_lk);
}
static void box_tell(void)
{
  char t[600];
  int o = 0;
  lock_in(&box_lk);
  u32 now = GetTickCount(), n = box_n < BOX ? box_n : BOX;
  LOGD("[box] the last %u transfers, ms before now: < from the phone, > to it, ! refused; bytes, how long it took, how it begins", n);
  for (u32 k = box_n - n; k != box_n; k++) {
    u32 i = k % BOX;
    const u8 *h = box[i].head;
    o += fmt(t + o, (int)sizeof t - o, "%s-%u %c%u %ums %02x%02x%02x%02x%02x%02x", o ? " | " : "", now - box[i].at, box[i].what, box[i].n, box[i].took, h[0], h[1], h[2], h[3], h[4], h[5]);
    if (o > 200) { LOGD("[box] %s", t); o = 0; }
  }
  if (o) LOGD("[box] %s", t);
  box_n = 0;
  lock_out(&box_lk);
}
static void tally_tell(u32 ms)
{
  lock_in(&box_lk);
  LOGD("[link] last %u ms: %u reads, the largest %u bytes, the longest wait between two %u ms, %u empty, %u failed; the longest work on one %u ms; %u writes, %u bytes, the slowest %u ms, %u refused", ms,
       tally.reads, tally.most, tally.gap, tally.empty, tally.failed, tally.feed, tally.writes, tally.wrote, tally.slowest, tally.refused);
  memset(&tally, 0, sizeof tally);
  lock_out(&box_lk);
}

/* ---- sending ---- */
static DWORD writer(void *unused)
{
  static u8 b[AA_FRAME_OUT];
  u32 told = 0;
  (void)unused;
  for (;;) {
    WaitForSingleObject(wake, 500);
    writing = 1;
    while (session_live) {
      int n = session_out(b, sizeof b), at = 0;
      if (n <= 0) break;
      u32 since = GetTickCount();
      for (int bad = 0; at < n && session_live; ) {
        DWORD put = 0, t = GetTickCount();
        int ok, gone = 0;
        if (by_air) { int k = net_write(b + at, n - at); gone = k < 0; ok = !gone; if (k > 0) put = (DWORD)k; }
        else { write_at = t | 1; ok = WriteFile(aoa, b + at, (DWORD)(n - at), &put, 0); }
        DWORD e = GetLastError(), took = GetTickCount() - t;
        write_at = 0;
        if (ok) wrote_at = GetTickCount();
        box_put(ok ? '>' : '!', t, took, ok ? put : (u32)(n - at), b + at);
        if (told < 12 || took > 500 || !ok) { char h[80]; told++; LOGD("[link] write %u of %d in %u ms, %s, error %u: %s", put, n - at, took, ok ? "ok" : "FAILED", ok ? 0 : e, hex_text(h, sizeof h, b + at, (u32)(n - at), 16)); }
        if (put && put <= (DWORD)(n - at)) { at += (int)put; bad = 0; continue; }
        /* a phone whose Android Auto has not started yet does not take anything: give it time at the start, not later */
        if (++bad > 3 && GetTickCount() - since > (session_stage() <= AA_VERSION ? 20000u : 4000u)) { stuck = 1; session_drop("the phone takes no data"); break; }
        if (by_air ? gone : !cable()) { session_drop(by_air ? "the Wi-Fi connection has broken" : "the phone was unplugged"); break; }
        if (!by_air) Sleep(50);
      }
    }
    writing = 0;
  }
  return 0;
}
void usb_wake(void) { if (wake) SetEvent(wake); }
void usb_retry(void) { again = 1; }

static int reconnect(void)
{
  DWORD on = 1;
  int r = control(RESET_PORT, &on, 4, 0, 0, 0);
  LOG("[usb] reset of the accessory: %d, error %u", r, GetLastError());
  for (int i = 0; i < 30 && cable(); i++) Sleep(100);
  if (await_accessory(10000, 0)) return 1;
  LOGE("[usb] the phone has not come back by itself");
  return 0;
}

/* ---- one session ---- */
static int crossed;                                    /* it ended because another program was reading as well */

/* ---- a phone that the car's own Android Auto has ----
 * It is reset, and comes back to this app. The car's app is busy with it at that moment, and a unit has restarted when a phone was taken from it
 * (in another way than this one). So a small file is written before the reset, straight to the disk, and taken away a minute later. Is it still
 * there at the next start, then no phone is taken from the car's app any more, and the driver is asked to plug it in anew; take_over = 2 dares it again.
 * Only on an IHU 3.0. A 3.2 has taken it over many times without harm, and a drive that ends within that minute must not cost the user the take-over. */
enum { LET_GO = 3000 };
static volatile int whose;
static int burnt;
static u32 took_at;
int usb_phone(void) { return whose; }
static HANDLE ours, burnt_event;                       /* what the service is told, and what it tells: a phone here is ours; a reset has gone wrong before */
static void now_is(int w) { whose = w; if (ours) { if (w == PHONE_OURS) SetEvent(ours); else ResetEvent(ours); } }
static void took(int on)
{
  wchar_t w[320];
  DWORD put;
  if (!old_unit()) return;
  wsprintfW(w, L"%stakeover.try", g_data);
  took_at = on ? GetTickCount() | 1 : 0;
  if (!on) { DeleteFileW(w); return; }
  log_flush();
  HANDLE h = CreateFileW(w, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | 0x80000000u, 0);     /* FILE_FLAG_WRITE_THROUGH */
  if (h == INVALID_HANDLE_VALUE) return;
  WriteFile(h, "1", 1, &put, 0);
  FlushFileBuffers(h);
  CloseHandle(h);
}
void usb_end(void) { if (took_at) took(0); }           /* the app leaves in good order: nothing has gone wrong */
static void took_check(void) { if (took_at && GetTickCount() - took_at > 60000) took(0); }
static void took_before(void)
{
  wchar_t w[320];
  wsprintfW(w, L"%stakeover.try", g_data);
  if (g_set.take_over == 2) {                          /* once: from here on it is 1 again */
    LOG("[usb] take_over = 2: the phone may be taken from the car's own Android Auto again");
    DeleteFileW(w);
    wsprintfW(w, L"%sservice.try", g_data);
    DeleteFileW(w);
    if (burnt_event) ResetEvent(burnt_event);
    g_set.take_over = 1;
    settings_save();
    return;
  }
  if (!old_unit()) return;
  if (!ihu_file_exists(w) && (!burnt_event || WaitForSingleObject(burnt_event, 0))) return;
  burnt = 1;
  LOGE("[usb] the last run ended within a minute of taking a phone from the car's own Android Auto: that is not done again (take_over = 2 dares it)");
}
static void ask_for_plug(void)
{
  now_is(PHONE_CARS);
  ui_link(0, "Phone found", "The car's own Android Auto has it. Unplug the phone and plug it in again.");
  while (cable()) Sleep(200);
  now_is(PHONE_NONE);
  again = 0;
}
static int talk(void)                                  /* 1: the connection broke, 0: the session came to an end of its own */
{
  static u8 b[65536];
  int broke = 0;
  crossed = 0;
  DWORD ms = 100, one = 1, wms = 3000, got;
  u32 bytes = 0, told = 0, tick = GetTickCount(), quiet = tick, bad = 0, left = 0;
  int leaving = 0;
  u32 told_at = tick, hushed = 0, kept_then = kept;
  memset(&tally, 0, sizeof tally); box_n = 0; wrote_at = tick;
  if (!by_air) {
    int a = control(READ_TIMEOUT, &ms, 4, 0, 0, 0), c = control(READ_RETURN, &one, 4, 0, 0, 0), d = control(WRITE_TIMEOUT, &wms, 4, 0, 0, 0);
    LOG("[usb] read wait %d, read size %d, write wait %d (1 is good)", a, c, d);
  }
  if (!by_air && control(DEVICE_INFO, 0, 0, b, INFO_SIZE, &got)) LOGD("[usb] accessory info: %u bytes", got);
  session_open(by_air);
  session_live = 1;
  usb_wake();
  while (session_stage() <= AA_RUNNING && session_stage() != AA_IDLE) {
    u32 t = GetTickCount();
    got = 0;
    int ok, k = 0;
    if (by_air) { k = net_read(b, sizeof b, 100); ok = k >= 0; got = k > 0 ? (DWORD)k : 0; }
    else ok = ReadFile(aoa, b, sizeof b, &got, 0);
    DWORD e = GetLastError();
    u32 now = GetTickCount();
    if (ok && got && got <= sizeof b) {
      if (told < 12) { char h[80]; told++; LOGD("[link] read %u: %s", got, hex_text(h, sizeof h, b, got, 16)); }
      box_put('<', t, now - t, got, b);
      if (hushed) { hushed = 0; LOG("[link] the phone is heard again after %u ms, %u bytes", now - quiet, got); }
      tally.reads++; if (got > tally.most) tally.most = got; if (now - quiet > tally.gap) tally.gap = now - quiet;
      bytes += got; bad = 0; quiet = now; kept_then = kept;
      session_feed(b, got);
      if (GetTickCount() - now > tally.feed) tally.feed = GetTickCount() - now;
      if (!by_air && session_crossed()) { crossed = 1; session_drop("the car's own Android Auto was reading from the phone as well"); break; }
    } else if (by_air) {
      if (k < 0) { broke = session_stage() < AA_ENDED; session_drop("the Wi-Fi connection has ended"); break; }
    } else {
      if (!ok && e) tally.failed++; else tally.empty++;
      if (!ok && e && bad++ < 5) LOGE("[usb] read failed, error %u", e);      /* failed with error 0: the driver's way to say that nothing has come */
      if (now - quiet > 200 && !cable()) { session_drop("the phone was unplugged"); break; }
      if (bad > 100) { session_drop("the USB driver gives nothing but errors"); break; }
      if (now - t < 20) {                              /* back at once: another program has changed the wait */
        control(READ_TIMEOUT, &ms, 4, 0, 0, 0); control(READ_RETURN, &one, 4, 0, 0, 0);
        Sleep(5);
      }
    }
    if (now - told_at >= 5000) { tally_tell(now - told_at); told_at = now; }
    /* It should answer a ping every two seconds. Before it is given up: what the driver says, and once more how we want to read. A program that asks the
     * driver for more bytes at a time than the phone has to say would silence it for us in just this way. */
    if (session_stage() == AA_RUNNING && now - quiet >= 2500 + 1000 * hushed) {
      u32 w = write_at;
      hushed++;
      LOG("[link] nothing from the phone for %u ms: connected %d, on the driver's list %d, news of data since then %u, the last write went through %u ms ago, %s", now - quiet, by_air ? 1 : cable(), by_air ? 0 : listed_now(),
          kept - kept_then, now - wrote_at, w ? "one is under way" : "none is under way");
      if (!by_air) { int a = control(READ_TIMEOUT, &ms, 4, 0, 0, 0), c = control(READ_RETURN, &one, 4, 0, 0, 0); if (hushed == 1) LOG("[link] the driver is told again how to read: %d %d", a, c); }
    }
    if (now - tick >= 100) { tick = now; session_tick(); took_check(); }
    /* a new start: the phone is told, and gets half a second to say goodbye */
    if (again && !leaving) { again = 0; leaving = 1; left = now; LOG("[usb] a new start is wanted"); session_bye(); }
    if (leaving && now - left > 500) session_drop("started again");
  }
  session_live = 0;
  if (!leaving) { tally_tell(GetTickCount() - told_at); box_tell(); }
  if (leaving) again = 1;                              /* the reader goes on without waiting for the button */
  for (int i = 0; i < 100 && writing; i++) Sleep(10);
  LOG("[link] the session is over, %u bytes were read", bytes);
  return broke;
}

static DWORD reader(void *unused)
{
  static aoap_device known[20];
  static plugged now, before;
  char air[200];
  u32 air_at = 0;
  int held = 0;                                         /* over Wi-Fi: not again by itself */
  int told = 0;                                         /* over Wi-Fi: how it ended is on the screen, until the next try */
  air[0] = 0;
  int tries = 0, failed = 0, away = 0;                 /* away: it was not there for a moment, after all tries */
  u32 since = 0, seen_list = 0, looked = 0, missed = 0, mark = 0;
  int mine = 0, crossings = 0, listed = 0;            /* mine: this connection was made while the car's app was kept out */
  (void)unused;
  memset(&before, 0, sizeof before);
  /* The car's own Android Auto asks for the screen once it has a phone, and the unit closes this app when it gets it. So it is kept out from the
   * first moment, not after the wait below. The service stops listening when it sees the first of these two. */
  CreateEventW(0, 1, 0, L"AAProdigy_view");
  held_event = CreateEventW(0, 1, 0, L"AAProdigy_held");
  ours = CreateEventW(0, 1, 0, L"AAProdigy_ours");
  burnt_event = CreateEventW(0, 1, 0, L"AAProdigy_burnt");
  if (session_ready() && open_driver()) keep_car_out_start();
  Sleep(1500);                                         /* the unit's libraries set themselves up while the window comes up */
  open_driver();
  LOG("[usb] at the start: %s", cable() ? "a phone is connected as an accessory" : "no accessory");
  registered(known, 20);
  took_before();
  thread_start("usb writer", writer, 0, 0, 245);
  for (;;) {
    if (!session_ready()) {                            /* without it no phone talks to us; until then all is left to the car's own app */
      ui_link(0, "No certificate could be loaded", "");
      again = 0;
      Sleep(250);
      continue;
    }
    if (aoa == INVALID_HANDLE_VALUE) open_driver();
    if (aoa != INVALID_HANDLE_VALUE) keep_car_out_start();
    if (cable()) {
      if (!mine) for (int i = 0; i < 5 && attached == mark; i++) Sleep(50);      /* the event comes a moment after the state */
      if (!mine && attached == mark && held_by_service()) { mine = 1; LOG("[usb] this phone was kept for the app while it was closed: the car's own Android Auto has not had it"); }
      if (!mine && attached == mark && g_set.take_over) {
        if (burnt) { ask_for_plug(); since = GetTickCount(); continue; }
        LOG("[usb] this phone was connected before this app listened: it is connected anew, so that the car's own Android Auto lets go of it");
        ui_link(0, "Phone found", "Taking it over from the car ...");
        took(1);
        now_is(PHONE_COMING);
        u32 asked = GetTickCount();
        reconnect();
        if (!cable()) { mine = 0; now_is(PHONE_NONE); since = GetTickCount(); continue; }
        /* to the car's app that was a phone being unplugged: it puts its picture and the decoder away by itself, and gets the time for it */
        while (old_unit() && cable() && GetTickCount() - asked < LET_GO) Sleep(100);
      }
      mine = 1; mark = attached; listed = 1; now_is(PHONE_OURS);
      ui_link(1, "Phone connected", "");
      u32 began = GetTickCount();
      stuck = 0;
      talk();
      int stage = session_stage();
      if (GetTickCount() - began > 60000) failed = 0;  /* it went well for long: the next failure is a first one again */
      failed = stage == AA_FAILED || stuck ? failed + 1 : 0;
      LOG("[usb] kept from the car's own Android Auto so far: %u connections, %u times data", attached, kept);
      if (!cable()) { mine = 0; now_is(PHONE_NONE); tries = 0; since = GetTickCount(); looked = since - 500; memset(&before, 0, sizeof before); continue; }     /* what is there now is judged anew */
      if (!crossed) crossings = 0;
      if (crossed && burnt) { ask_for_plug(); mine = 0; since = GetTickCount(); continue; }
      if (crossed) took(1);
      /* still there: once more by itself after a failure, otherwise when the user says so or the phone is plugged in anew */
      if (crossed && crossings < 3) { crossings++; LOG("[usb] two programs on one phone: connected anew, %d of 3", crossings); Sleep(300); }
      else if (failed == 1) { Sleep(1500); }
      else { LOG("[usb] waiting for the button or for the phone to be plugged in again"); while (cable() && !again) Sleep(200); failed = 0; crossings = 0; }
      again = 0;
      if (cable()) { reconnect(); if (cable()) mark = attached; }
      continue;
    }
    mine = 0; now_is(PHONE_NONE);
    took_check();
    if (GetTickCount() - looked >= 500) {
      looked = GetTickCount();
      look(&now);
      if (now.there) missed = looked;
      if (!same(&now, &before) && (now.there || looked - missed > 2500)) {     /* a device that is being reset is away for a moment */
        if (now.there) LOG("[usb] found: vendor %04x product %04x at DUM%d:, serial number %s", now.vendor, now.product, now.at, now.serial[0] ? "yes" : "none");
        else { LOG("[usb] taken out"); failed = 0; }
        before = now; tries = 0; held = 0; since = GetTickCount();
      } else if (now.there) {
        before.at = now.at;
        if (away) { LOG("[usb] it was taken out and put in again, perhaps into the other socket"); tries = 0; since = GetTickCount(); }
      }
      away = !now.there && before.there && tries >= 2;
    }
    if (again) { again = 0; held = 0; air_at = 0; tries = 0; since = GetTickCount(); LOG("[usb] looking again"); registered(known, 20); listed = 0; }
    /* no cable: a phone that waits on the Wi-Fi network? */
    if (g_set.wireless && !held && (!before.there || tries >= 2) && GetTickCount() - air_at > 3000) {
      told = 0;
      if (net_find(air, sizeof air)) {
        by_air = 1;
        ui_link(1, "Phone connected over Wi-Fi", "");
        int broke = talk();
        net_close();
        by_air = 0;
        int stage = session_stage();
        failed = stage == AA_FAILED ? failed + 1 : 0;
        if (failed >= 2 || session_silent() || (stage == AA_ENDED && !broke)) { held = 1; failed = 0; LOG("[net] waiting for the button"); }
        air_at = GetTickCount();
        told = 1;
        continue;
      }
      air_at = GetTickCount();
    }
    if (held) { Sleep(250); continue; }                /* what went wrong stays on the screen */
    if (!before.there) {
      if (!listed) { listed = 1; list_devices(); }
      if (GetTickCount() - seen_list > 30000) { seen_list = GetTickCount(); registered(known, 20); }
      if (!told) ui_link(0, "Connect your phone", g_set.wireless && air[0] ? air : aoa == INVALID_HANDLE_VALUE ? "The unit's USB driver for phones cannot be opened: only Wi-Fi is possible."
              : g_set.wireless ? "Plug it in and unlock it, or put the car on the phone's Wi-Fi hotspot." : "Plug it in with a USB cable and unlock it.");
    } else if (before.vendor == 0x05AC) ui_link(0, "This is an iPhone", "Android Auto needs an Android phone.");
    else if (!before.serial[0]) ui_link(0, "This device has no serial number", "The unit cannot ask it for Android Auto.");
    else if (!g_set.take_over) ui_link(0, "Phone found", "Waiting for the car to switch it over (take_over = 0).");
    else if (!now.there) ;                             /* away for a moment, or taken out: the next looks tell */
    else if (tries < 2) {
      /* the car's own app does this by itself, usually within three seconds; two resets at once would only disturb each other */
      car_processes(0);
      if (car_stock_app && GetTickCount() - since < 4000) ui_link(0, "Phone found", "Giving the car a moment to switch it over ...");
      else { tries++; if (!put_into_accessory_mode(&before)) since = GetTickCount(); }
    } else ui_link(0, "The phone does not switch to Android Auto", is_mute(before.serial) ? HINT " Otherwise unlock the phone, or try another cable." : "Unlock it, allow Android Auto, and try another cable. Then press Try again.");
    Sleep(250);
  }
  return 0;
}

void usb_start(void)
{
  wake = CreateEventW(0, 0, 0, 0);
  lock_init(&box_lk);
  ui_link(0, "Starting", "");
  thread_start("usb reader", reader, 0, 256 * 1024, 240);
}
