/* plane.c - the live map: draws the phone's second picture on the plane that the unit's own navigation uses for the driver display.
 *
 * It has run in a car in this form (2.4.0-beta, an IHU 3.2). All of it was read in the unit's code (IHU 3.2): "surface 1" of GraphicsLib.dll is a plane of 640x480
 * on the second display output. It has two buffers, and the navigation draws into them whenever it likes. A map drawn into the same two
 * flickers, as a car has shown: every picture of the navigation brings its own map back.
 *
 * So the live map has memory of its own. The display reads the plane from two addresses, which are set when the unit starts; showing the
 * other buffer only changes which of the two is read. Here both are pointed at a buffer of ours. The navigation goes on with its own two,
 * which nobody sees meanwhile, and at the end the two addresses are put back. Nothing is flipped, so no lock of the plane is waited for.
 *
 *   open:  which addresses the car uses (GraphicsLib) -> the display must hold exactly these, or hands off -> two buffers of our own
 *   draw:  the picture into the buffer that is not shown -> both addresses to it
 *   close: the car's two addresses -> only then our memory is given back
 *
 * The addresses stay as they are when a program dies. So the file plane.own says what is ours and what was the car's for as long as it lasts:
 * the crash handler puts them back at once, and if that did not happen either, the next start does.
 * The driver is spoken to directly: GraphicsLib's own class for it ends the program when a call fails.
 *
 * All on one thread, map.c's, but for plane_check, plane_repair, plane_dare and plane_crash. */
#include "unit.h"
#include "strip.h"

enum { W = 640, H = 480, BYTES = W * H * 4 };
enum { FIRST = 0x1B6, SECOND = 0x1B7, ORDER = 0x27D, PLACE = 0xF0, OURS = 0x20 };      /* the driver's numbers: the two addresses of plane 2; the planes of the second output, four bits each */
enum { READ = (int)0x8000000Cu, WRITE = (int)0x80000008u, VERSION = 0x12090003 };
enum { OBJECT = 0x400, TAKEN_MOST = 10, REST = 20 };   /* the largest object is known to have 0xD4 bytes; REST: a picture of the display takes 17 ms */
#define GUARD 0x5AFE0B1Du

typedef struct { u32 body[OBJECT / 4], guard[4]; } object;
typedef struct { void *base, *first; u32 first_protect, size, state, protect, type; } region;     /* MEMORY_BASIC_INFORMATION */
typedef struct { int w, h, zero; u32 shown, back, more; } surface;

static struct {
  void (*make)(void *); void (*end)(void *);
  int (*open)(void *, int, int);
  void (*show)(void *, int);
  int (*width)(void *); int (*height)(void *);
  u32 (*front)(void *); u32 (*back)(void *);
  void *(*reserve)(int, int, surface *); int (*release)(void *);
  void (*info)(int, unsigned, surface *);
  void (*view_make)(void *); void (*view_end)(void *);
  int (*view)(void *, u32, u32, u32 *); int (*view_close)(void *);
  DWORD (*query)(const void *, region *, DWORD);
} f;

static HANDLE driver;
static object window[2] __attribute__((aligned(64)));
static int view_built[2], view_open[2];
static void *piece[2];
static u8 *mem[2];
static u32 phys[2], cars[2];                           /* ours, and the car's */
static volatile int ours;                              /* the display may be reading our memory */
static volatile int changing;                          /* between the last look at `stop` and the end of the write */
static volatile int stop;                              /* the program ends or has crashed: nothing of ours goes on the display any more in this run */
static int state;                                      /* 0 closed, 1 open, -1 it cannot be done on this unit or did not work */
static int next, uncovered;                            /* uncovered: the navigation had hidden the plane and it was shown for us */
static u32 frames, taken, slowest, last_at;
static volatile int hold;                              /* the last run ended while this was starting */
static int marked;

/* ---- as video.c does with the decoder: a mark on the disk while it starts, so that nothing fails again and again ---- */
static int keep(const wchar_t *w, const void *what, DWORD n)      /* 1: all of it is on the disk */
{
  DWORD put = 0;
  HANDLE h = CreateFileW(w, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | 0x80000000u, 0);     /* FILE_FLAG_WRITE_THROUGH */
  if (h == INVALID_HANDLE_VALUE) return 0;
  int ok = WriteFile(h, what, n, &put, 0) && put == n;
  ok = FlushFileBuffers(h) && ok;
  CloseHandle(h);
  return ok;
}
static void marker(wchar_t *w) { wsprintfW(w, L"%splane.try", g_data); }
static void mark(int on)
{
  wchar_t w[320];
  if (on == marked) return;
  marked = on;
  marker(w);
  if (!on) { DeleteFileW(w); return; }
  log_flush();
  keep(w, "1", 1);
}
void plane_check(void)
{
  wchar_t w[320];
  marker(w);
  if (!ihu_file_exists(w)) return;
  hold = marked = 1;
  LOGE("[plane] the last run ended while the live map was starting: it is left alone until \"Live\" is chosen anew");
}
void plane_dare(void) { if (hold) { mark(0); hold = 0; } }      /* the mark first: held, the map's thread does not touch it */

int plane_held(void) { return hold; }

/* ---- the display's registers ---- */
static int read_register(u32 number, u32 *value) { DWORD got = 0; return DeviceIoControl(driver, READ, &number, 4, value, 4, &got, 0) && got == 4; }
static int write_both(u32 first, u32 second)           /* in one call, with the driver's own lock around the two */
{
  u32 a[7] = { 2, FIRST, first, 0xFFFFFFFFu, SECOND, second, 0xFFFFFFFFu }, none[4];
  DWORD got = 0;
  return DeviceIoControl(driver, WRITE, a, sizeof a, none, sizeof none, &got, 0) != 0;
}
static int driver_open(void)
{
  static const wchar_t version[] = L"11.103";
  DWORD got = 0;
  if (driver) return 1;
  HANDLE h = CreateFileW(L"DTD1:", GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  if (h == INVALID_HANDLE_VALUE) { LOGE("[plane] the display's driver cannot be opened, error %u", GetLastError()); return 0; }
  if (!DeviceIoControl(h, VERSION, (void *)version, sizeof version, 0, 0, &got, 0)) { LOGE("[plane] the display's driver is another version than 11.103"); CloseHandle(h); return 0; }
  driver = h;
  return 1;
}

/* ---- the unit's library ---- */
static int look_up(void)
{
  static int done;
  if (done) return done > 0;
  done = -1;
  HANDLE g = dll_load("GraphicsLib.dll"), core = dll_load("coredll.dll");
  if (!g || !core) return 0;
  f.make = dll_function(g, "??0NPrimarySurface@@QAA@XZ");
  f.end = dll_function(g, "??1NPrimarySurface@@UAA@XZ");
  f.open = dll_function(g, "?Open@NPrimarySurface@@QAAHHH@Z");
  f.show = dll_function(g, "?Show@NPrimarySurface@@QAAXH@Z");
  f.width = dll_function(g, "?GetWidth@NSurface@@QAAHXZ");
  f.height = dll_function(g, "?GetHeight@NSurface@@QAAHXZ");
  f.front = dll_function(g, "?GetCurrentDisplayingAddress@NSurface@@QAAKXZ");
  f.back = dll_function(g, "?GetCurrent3DRenderAddress@NSurface@@QAAKXZ");
  f.reserve = dll_function(g, "NGFX_CreatePixmapSurface");
  f.release = dll_function(g, "NGFX_DeletePixmapSurface");
  f.info = dll_function(g, "NGFX_GetSurfaceInfo");
  f.view_make = dll_function(g, "??0NUGMAccess@@QAA@XZ");
  f.view_end = dll_function(g, "??1NUGMAccess@@UAA@XZ");
  f.view = dll_function(g, "?Open@NUGMAccess@@QAAHKKPAK@Z");
  f.view_close = dll_function(g, "?Close@NUGMAccess@@QAAHXZ");
  f.query = dll_function(core, "VirtualQuery");
  if (!f.make || !f.end || !f.open || !f.show || !f.width || !f.height || !f.front || !f.back || !f.reserve || !f.release || !f.info
      || !f.view_make || !f.view_end || !f.view || !f.view_close || !f.query) return 0;
  done = 1;
  return 1;
}

static void fresh(object *o) { memset(o, 0, sizeof *o); for (int i = 0; i < 4; i++) o->guard[i] = GUARD; }
static int whole(const object *o) { for (int i = 0; i < 4; i++) if (o->guard[i] != GUARD) return 0; return 1; }
static int apart(u32 a, u32 b) { return a && b && !((a | b) & 15) && a <= 0xFFFFFFFFu - BYTES && b <= 0xFFFFFFFFu - BYTES && (a < b ? b - a : a - b) >= BYTES; }

/* the addresses that the car's own programs draw to, from the memory they share, in the order of the two registers: swapped, the navigation
 * would paint what is on show. show: the plane is put among those of the second output */
static int cars_own(u32 *a, u32 *b, int show)
{
  static object s __attribute__((aligned(64)));
  fresh(&s);
  f.make(s.body);
  int ok = f.open(s.body, 1, 0) == 1 && whole(&s) && s.body[2] == 2 && f.width(s.body) == W && f.height(s.body) == H;      /* word 2: the number of its plane */
  if (ok) {
    u32 shown = f.front(s.body);                       /* only this one: the navigation may flip before a second question */
    *a = s.body[8]; *b = s.body[9];
    ok = apart(*a, *b) && (shown == *a || shown == *b);
  }
  else LOGE("[plane] surface 1 is not as we know it: plane %u", s.body[2]);
  if (ok && show) f.show(s.body, -1);                  /* at once, without a flip */
  f.end(s.body);
  return ok;
}
static int is_ours(u32 a) { return a && (a == phys[0] || a == phys[1]); }

static int writable(const u8 *p)                       /* all of a buffer is there, and may be written */
{
  region m;
  memset(&m, 0, sizeof m);
  if (!p || ((u32)(size_t)p & 3) || !f.query(p, &m, sizeof m)) return 0;
  if (m.state != 0x1000 || (m.protect & 0x101) || !(m.protect & 0x44)) return 0;     /* committed; not closed, no guard; read and write */
  u32 at = (u32)(p - (const u8 *)m.base);
  return at < m.size && BYTES <= m.size - at;
}

/* ---- what is left behind if the program dies ---- */
static void own_file(wchar_t *w) { wsprintfW(w, L"%splane.own", g_data); }
void plane_stop(void) { stop = 1; __sync_synchronize(); }
int plane_busy(void) { return ours || changing; }
void plane_crash(void)                                 /* from the crash handler, on any thread; the others go on meanwhile */
{
  u32 a = 0, b = 0;
  plane_stop();
  for (int i = 0; i < 50 && changing; i++) Sleep(2);   /* not for ever: the crash may be in there */
  if (!ours || !driver) return;
  int known = read_register(FIRST, &a) && read_register(SECOND, &b);
  if (!known || is_ours(a) || is_ours(b)) write_both(cars[0], cars[1]);      /* `ours` stays: if the program lives on, let_go does the rest */
}
void plane_repair(void)                                /* at the start, once Qt is up */
{
  wchar_t w[320], tries[320];
  DWORD n = 0;
  u32 a, b, now[2], *was;
  own_file(w);
  if (!ihu_file_exists(w)) return;
  /* a repair that ends the program must not do so at every start */
  wsprintfW(tries, L"%splane.fix", g_data);
  u8 *t = ihu_file_exists(tries) ? ihu_read_file(tries, &n) : 0, count = t && n ? t[0] : 0;
  if (t) ihu_free(t);
  if (count >= 2) {
    LOGE("[plane] putting the car's map back has ended the program twice: it is left alone. A restart of the unit does it");
    DeleteFileW(w); DeleteFileW(tries);
    return;
  }
  count++;
  keep(tries, &count, 1);
  n = 0;
  was = ihu_read_file(w, &n);
  int done = was && n != 8;                            /* shorter: the run ended before anything was changed */
  if (was && !done && look_up() && driver_open() && cars_own(&a, &b, 0) && read_register(FIRST, &now[0]) && read_register(SECOND, &now[1])) {
    int left = (now[0] == was[0] || now[0] == was[1]) && (now[1] == was[0] || now[1] == was[1]) && !(now[0] == a && now[1] == b);
    done = !left || write_both(a, b);
    if (left) LOGE("[plane] the last run ended with its map on the driver display: the car's own is put back: %s", done ? "done" : "refused");
    else LOG("[plane] the last run ended with its map on the driver display; the car has its own back already");
  } else if (!done) LOGE("[plane] the last run ended with its map on the driver display, and it cannot be looked at: again at the next start");
  if (was) ihu_free(was);
  if (done) DeleteFileW(w);
  DeleteFileW(tries);
}

/* ---- */
static void let_go(void)                               /* the car's addresses first, our memory after that. Refused: all stays, `ours` too, and plane_close or plane_forget tries again */
{
  wchar_t w[320];
  if (ours) {
    u32 a = 0, b = 0;
    int known = read_register(FIRST, &a) && read_register(SECOND, &b);
    if (!known || is_ours(a) || is_ours(b)) {          /* another's addresses are not touched */
      if (cars_own(&a, &b, 0)) { cars[0] = a; cars[1] = b; }
      surface s;
      memset(&s, 0, sizeof s);
      if (uncovered) f.info(0, 1, &s);                 /* the navigation had nothing to show: no old map of its own comes back */
      if (uncovered && s.w == W && s.h == H && writable((u8 *)(size_t)s.shown) && writable((u8 *)(size_t)s.back)) { memset((void *)(size_t)s.shown, 0, BYTES); memset((void *)(size_t)s.back, 0, BYTES); }
      if (!write_both(cars[0], cars[1])) { LOGE("[plane] the car's addresses cannot be put back"); return; }
    }
    Sleep(3 * REST);                                   /* the display still reads the old one until its next picture */
    own_file(w);
    DeleteFileW(w);
    ours = 0;                                          /* last: map_end waits for it */
  }
  for (int i = 1; i >= 0; i--) {
    if (view_open[i]) f.view_close(window[i].body);
    if (view_built[i]) f.view_end(window[i].body);
    if (piece[i]) f.release(piece[i]);
    view_open[i] = view_built[i] = 0; piece[i] = 0; mem[i] = 0; phys[i] = 0;
  }
  uncovered = 0;
}

/* The plane is in a fixed table, so a unit with the 8-inch display has it too, where nobody would see it. The unit's own navigation draws its
 * map there only if this says 2, or nothing at all: APS_SystemSetting is made and asked as the night setting is in car.c. */
static int other_display(void)
{
  static u32 setting[64];                              /* an APS_SystemSetting has 108 bytes */
  HANDLE as = dll_load("AppSettingLib.dll");
  void *(*make)(void *) = dll_function(as, "??0APS_SystemSetting@@QAA@XZ");
  unsigned char (*kind)(void *) = dll_function(as, "?GetCombinedInstrument@APS_SharedMemoryCarConfigGetter@@QAAEXZ");
  void (*drop)(void *) = dll_function(as, "??1APS_SystemSetting@@UAA@XZ");
  if (!make || !kind || !drop) return 0;
  make(setting);
  int k = kind(setting) & 0xFF;
  if (!k) mark(0);                                     /* the app may be closed meanwhile: that is no crash */
  for (int i = 0; !k && i < 300 && !stop; i++) { Sleep(10); k = kind(setting) & 0xFF; }      /* not known yet: the navigation asks for 3 s too, then takes it for 2 */
  drop(setting);
  if (stop) return 0;
  mark(1);
  LOG("[plane] the unit says its driver display is of kind %d", k);
  return k && k != 2;
}

static int refuse(const char *why, u32 a, u32 b) { LOGE("[plane] %s (%x, %x)", why, a, b); let_go(); return 0; }

static int open_it(void)
{
  u32 a = 0, b = 0;
  wchar_t w[320];
  if (!look_up()) return 0;
  mark(1);
  if (other_display()) { LOGE("[plane] only the 12.3-inch driver display (kind 2) shows a map"); return 0; }
  if (stop || !driver_open()) return 0;
  if (!cars_own(&cars[0], &cars[1], 0)) return refuse("that is not the driver display's plane as we know it", cars[0], cars[1]);
  /* the one check that the numbers of the registers are right: they hold what the car's library says. Anything else: hands off */
  if (!read_register(FIRST, &a) || !read_register(SECOND, &b) || a != cars[0] || b != cars[1]) return refuse("the display reads other addresses than the car's", a, b);
  LOG("[plane] the car's buffers are %x and %x", a, b);
  for (int i = 0; i < 2; i++) {
    surface s;
    u32 at = 0;
    memset(&s, 0, sizeof s);
    piece[i] = f.reserve(W, H, &s);
    if (!piece[i]) return refuse("no video memory for a buffer", (u32)i, 0);
    phys[i] = f.back(piece[i]);
    fresh(&window[i]);
    f.view_make(window[i].body); view_built[i] = 1;
    view_open[i] = f.view(window[i].body, phys[i], BYTES, &at) == 1;
    if (!whole(&window[i])) return refuse("the memory object is larger than expected", (u32)i, 0);
    if (!view_open[i] || !writable((u8 *)(size_t)at)) return refuse("a buffer is not all there", phys[i], at);
    mem[i] = (u8 *)(size_t)at;
  }
  if (!apart(phys[0], phys[1]) || !apart(phys[0], a) || !apart(phys[0], b) || !apart(phys[1], a) || !apart(phys[1], b)) return refuse("our memory is not our own", phys[0], phys[1]);
  LOG("[plane] ours are %x and %x", phys[0], phys[1]);
  own_file(w);
  if (!keep(w, phys, sizeof phys)) { DeleteFileW(w); return refuse("no note of it can be kept on the disk", 0, 0); }
  frames = taken = slowest = 0; next = 0; last_at = GetTickCount() - REST;
  return 1;
}

/* ---- the picture ---- */
static void paint(u8 *to, const cluster_picture *p, int turn)      /* the W x H in the middle, point for point; turn: our card over it */
{
  static u32 line[W] __attribute__((aligned(64)));     /* the memory is slow to write in small pieces */
  int left = ((p->w - W) / 2) & ~1, top = ((p->h - H) / 2) & ~1;
  for (int r = 0; r < H; r++, to += W * 4) {
    int c = (top + r) / 2 * p->uv_row + left / 2;
    row_to_bgra(line, p->y + (top + r) * p->y_row + left, p->u + c, p->v + c, W);
    if (turn) strip_row(r, line, 0, W);
    copy_fast(to, line, sizeof line);
  }
}

static int give_up(const char *why, u32 a, u32 b)
{
  LOGE("[plane] after %u frames: %s (%x, %x). The still map instead", frames, why, a, b);
  let_go(); mark(0); state = -1;
  return 0;
}

int plane_draw(const cluster_picture *p, int turn)     /* 0: it does not work, now and until plane_forget */
{
  u32 a = 0, b = 0, order = 0, t = GetTickCount();
  if (hold || state < 0) return 0;
  if (stop) return ours ? give_up("the program ends, or something in it has crashed", 0, 0) : 0;
  if (p->w < W || p->h < H) return 0;
  if (!state) {
    state = open_it() ? 1 : -1;
    if (state < 0) { mark(0); LOGE("[plane] no live map: the still one instead"); return 0; }
    t = GetTickCount();
  }
  if (frames && t - last_at < REST) Sleep(REST - (t - last_at));      /* the other buffer may be on the display still */
  paint(mem[next], p, turn);
  /* only now, so that next to nothing can happen between this look and the change */
  if (!read_register(FIRST, &a) || !read_register(SECOND, &b) || !read_register(ORDER, &order)) return give_up("the display's driver does not answer", GetLastError(), 0);
  if (ours && !(is_ours(a) && is_ours(b))) {           /* the unit has set up its display anew, or another program does what we do */
    u32 now[2] = { 0, 0 };
    if (!cars_own(&now[0], &now[1], 0) || a != now[0] || b != now[1]) return give_up("another program has the driver display", a, b);
    if (++taken > TAKEN_MOST) return give_up("the car takes the driver display back again and again", a, b);
    cars[0] = a; cars[1] = b;
    LOG("[plane] the car has set its own addresses again, %x and %x: ours once more", a, b);
  }
  if (!ours && (a != cars[0] || b != cars[1])) return give_up("the display reads other addresses than the car's", a, b);
  changing = 1;
  __sync_synchronize();                                /* plane_stop writes and reads the two the other way round */
  if (stop) { changing = 0; return give_up("the program ends, or something in it has crashed", 0, 0); }
  ours = 1;                                            /* before the call: a crash inside it is put right as well */
  int put = write_both(phys[next], phys[next]);
  __sync_synchronize();
  changing = 0;
  if (!put) return give_up("the display does not take our address", phys[next], 0);
  last_at = GetTickCount();
  next ^= 1;
  if ((order & PLACE) != OURS) {                       /* the navigation hides the plane when it has nothing to draw. Only now: our picture is on it */
    if (order & PLACE) return give_up("another plane has the map's place", order, 0);
    uncovered = 1;
    if (!cars_own(&a, &b, 1)) return give_up("the plane cannot be shown", a, b);
  }
  t = last_at - t;
  if (t > slowest) slowest = t;
  if (!frames++) LOG("[plane] the first frame is given, after %u ms", t);
  if (frames == 30) mark(0);
  if (frames % 900 == 30) LOG("[plane] %u frames, taken back %u times, the slowest took %u ms", frames, taken, slowest);
  return 1;
}

void plane_close(void)                                 /* the driver display is the navigation's again, with what it has drawn meanwhile */
{
  if (state < 0 && ours) let_go();                     /* it was refused before */
  if (state <= 0) return;
  let_go();
  mark(0);
  state = ours ? -1 : 0;
  LOG("[plane] closed after %u frames, taken back %u times", frames, taken);
}
void plane_forget(void) { if (state < 0 && !ours) state = 0; }  /* a new session may try again */
