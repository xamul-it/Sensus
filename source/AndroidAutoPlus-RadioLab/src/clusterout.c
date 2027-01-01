/* clusterout.c - pictures on the display in front of the driver of an IHU 3.0.
 *
 * The unit's second display output is a surface of 640 x 480 points with two buffers, which GraphicsLib.dll hands out as
 * NPrimarySurface::Open(1, 1). A picture is scaled and converted into the buffer that is not shown, then the two change places
 * between two pictures of the display. The buffers are video memory: NUGMAccess shows them to this program.
 *
 *   open:  the object, Open(1, 1), its size, the two addresses, a view of each, both made black
 *   draw:  which buffer is the hidden one -> the picture into it -> Show, the first time -> Flip -> WaitForFlipDone
 *   close: both black, the views away, Hide, the object away
 *
 * That this works on the unit is known from an open project that shows another phone's map this way; none of it has been in a car
 * with this program. So everything is looked up by name, every answer is checked, and at the first surprise the display is given
 * back and left alone. Left out on purpose: the unit's picture converter (VSP1:), which the main picture's own decoder path may be
 * using at the same moment, the graphics processor, the display's registers and the car's own programs and files.
 *
 * The car decides itself what the driver display shows in its middle; this file does not change that choice.
 *
 * Care, as for the decoder in video.c: a small file is written before the display is touched for the first time, and taken away when
 * pictures have been shown for a while. Is it still there at the next start, then the display is left alone until the user asks. */
#include "cluster.h"
#include "strip.h"

enum { W = CLUSTER_W, H = CLUSTER_H, BYTES = W * H * 4, BLACK = (int)0xFF000000u };
enum { OBJECT = 0x400 };                               /* the largest of the two objects is known to have 0xD4 bytes */
enum { PROOF_MS = 20000, PROOF_PICTURES = 30, SLOW_MS = 500, SLOW_MOST = 3, SKIP_MOST = 30 };
#define GUARD 0x5AFE0B1Du

typedef struct { u32 body[OBJECT / 4], guard[4]; } object;
typedef struct { void *base, *first; u32 first_protect, size, state, protect, type; } region;     /* MEMORY_BASIC_INFORMATION */

static struct {
  void (*make)(void *); void (*end)(void *);
  int (*open)(void *, int, int);
  void (*show)(void *, int); void (*hide)(void *, int);
  void (*flip)(void *, int, int); void (*flipped)(void *);
  int (*width)(void *); int (*height)(void *);
  u32 (*front)(void *); u32 (*back)(void *);
  void (*view_make)(void *); void (*view_end)(void *);
  int (*view)(void *, u32, u32, u32 *); int (*view_close)(void *);
  DWORD (*query)(const void *, region *, DWORD);
} f;
static int looked_up;                                  /* 1: all are there, -1: not on this unit */

static object surface __attribute__((aligned(64))), window[2] __attribute__((aligned(64)));
static int state;                                      /* 0: closed, 1: ours, -1: given back after a surprise, until it is closed */
static int built, opened, shown, view_built[2], view_open[2];
static u32 phys[2];
static u8 *mem[2];
static u32 opened_at, pictures, skipped, slow;
static struct { u32 n, paint, paint_most, flip, flip_most, others; } sum;     /* of the last 300 pictures. others: somebody else had changed the buffers since ours */
static u32 ours;                                       /* the buffer we showed last */

/* ---- care ---- */
static volatile int hold;
static int marked, checked, proven;                   /* proven: it has worked in this run */
static void marker(wchar_t *w) { wsprintfW(w, L"%sdisplay.try", g_data); }
static void mark(int on)
{
  wchar_t w[320];
  DWORD put;
  if (on == marked) return;
  marked = on;
  marker(w);
  if (!on) { DeleteFileW(w); return; }
  log_flush();
  HANDLE h = CreateFileW(w, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | 0x80000000u, 0);     /* FILE_FLAG_WRITE_THROUGH */
  if (h == INVALID_HANDLE_VALUE) return;
  WriteFile(h, "1", 1, &put, 0);
  FlushFileBuffers(h);
  CloseHandle(h);
}
void clusterout_check(void)
{
  wchar_t w[320];
  if (checked) return;
  checked = 1;
  marker(w);
  if (!ihu_file_exists(w)) return;
  hold = marked = 1;
  LOGE("[surface] the last run ended while the driver display was new to it: the display is left alone until the user asks for it again");
}
void clusterout_dare(void) { clusterout_check(); if (hold) LOG("[surface] the user wants the driver display all the same"); hold = 0; }
int clusterout_held(void) { clusterout_check(); return hold; }

/* ---- the unit's library ---- */
static int look_up(void)
{
  if (looked_up) return looked_up > 0;
  looked_up = -1;
  HANDLE dll = dll_load("\\Windows\\GraphicsLib.dll"), core = dll_load("coredll.dll");
  if (!dll || !core) return 0;
  f.make = dll_function(dll, "??0NPrimarySurface@@QAA@XZ");
  f.end = dll_function(dll, "??1NPrimarySurface@@UAA@XZ");
  f.open = dll_function(dll, "?Open@NPrimarySurface@@QAAHHH@Z");
  f.show = dll_function(dll, "?Show@NPrimarySurface@@QAAXH@Z");
  f.hide = dll_function(dll, "?Hide@NPrimarySurface@@QAAXH@Z");
  f.flip = dll_function(dll, "?Flip@NPrimarySurface@@QAAXHH@Z");
  f.flipped = dll_function(dll, "?WaitForFlipDone@NPrimarySurface@@QAAXXZ");
  f.width = dll_function(dll, "?GetWidth@NSurface@@QAAHXZ");
  f.height = dll_function(dll, "?GetHeight@NSurface@@QAAHXZ");
  f.front = dll_function(dll, "?GetCurrentDisplayingAddress@NSurface@@QAAKXZ");
  f.back = dll_function(dll, "?GetCurrent3DRenderAddress@NSurface@@QAAKXZ");
  f.view_make = dll_function(dll, "??0NUGMAccess@@QAA@XZ");
  f.view_end = dll_function(dll, "??1NUGMAccess@@UAA@XZ");
  f.view = dll_function(dll, "?Open@NUGMAccess@@QAAHKKPAK@Z");
  f.view_close = dll_function(dll, "?Close@NUGMAccess@@QAAHXZ");
  f.query = dll_function(core, "VirtualQuery");
  if (!f.make || !f.end || !f.open || !f.show || !f.hide || !f.flip || !f.flipped || !f.width || !f.height || !f.front || !f.back
      || !f.view_make || !f.view_end || !f.view || !f.view_close || !f.query) return 0;
  looked_up = 1;
  return 1;
}

static void fresh(object *o) { memset(o, 0, sizeof *o); for (int i = 0; i < 4; i++) o->guard[i] = GUARD; }
static int whole(const object *o) { for (int i = 0; i < 4; i++) if (o->guard[i] != GUARD) return 0; return 1; }

static int usable(u32 a, u32 b)                        /* two different pieces of video memory that do not touch */
{
  if (!a || !b || a == 0xFFFFFFFFu || b == 0xFFFFFFFFu || a > 0xFFFFFFFFu - BYTES || b > 0xFFFFFFFFu - BYTES) return 0;
  return a < b ? b - a >= BYTES : a - b >= BYTES;
}

static int writable(const u8 *p)                       /* all of a buffer is there, and may be written */
{
  region m;
  memset(&m, 0, sizeof m);
  if (!p || ((u32)(size_t)p & 3) || !f.query(p, &m, sizeof m)) return 0;
  if (m.state != 0x1000 || (m.protect & 0x101) || !(m.protect & 0x44)) return 0;     /* committed; not closed, no guard; read and write */
  u32 at = (u32)(p - (const u8 *)m.base);
  return at < m.size && BYTES <= m.size - at;
}

static void black(u8 *to)
{
  u32 *p = (u32 *)(void *)to;
  for (int i = 0; i < W * H; i++) p[i] = (u32)BLACK;
}

/* what was built is taken down in the opposite order; nothing is asked of the library that was not started */
static void give_back(void)
{
  for (int i = 0; i < 2; i++) if (mem[i] && shown) black(mem[i]);     /* no stale map stays on the display, whatever Hide does */
  for (int i = 1; i >= 0; i--) {
    if (view_open[i]) f.view_close(window[i].body);
    if (view_built[i]) f.view_end(window[i].body);
    view_open[i] = view_built[i] = 0; mem[i] = 0; phys[i] = 0;
  }
  if (shown) f.hide(surface.body, 0);
  if (built) f.end(surface.body);
  shown = opened = built = 0;
}

static int refuse(const char *why, int a, int b)
{
  int touched = shown;
  LOGE("[surface] %s (%x, %x): the driver display is left as the car has it", why, a, b);
  give_back();
  if (!touched && !hold) mark(0);                      /* it said no in good order and nothing was shown: nothing to be careful about */
  state = -1;
  log_flush();
  return 0;
}

int clusterout_open(void)
{
  clusterout_check();
  if (state) return state > 0;
  if (hold) return 0;
  if (!look_up()) { state = -1; LOGE("[surface] this unit has no driver display that a program can draw on"); return 0; }
  LOG("[surface] the driver display is asked for");
  if (!proven) mark(1);
  pictures = skipped = slow = 0;
  memset(&sum, 0, sizeof sum);
  fresh(&surface); fresh(&window[0]); fresh(&window[1]);
  f.make(surface.body); built = 1;
  int ok = f.open(surface.body, 1, 1);
  if (!whole(&surface)) return refuse("the surface object is larger than expected", ok, 0);
  if (ok != 1) return refuse("the unit does not give the surface", ok, 0);
  opened = 1;
  int w = f.width(surface.body), h = f.height(surface.body);
  if (w != W || h != H) return refuse("the surface has another size", w, h);
  u32 a = f.front(surface.body), b = f.back(surface.body);
  int early = 0;
  if (!usable(a, b)) {                                 /* perhaps it has its memory only once it is shown */
    f.show(surface.body, 0); shown = early = 1;
    a = f.front(surface.body); b = f.back(surface.body);
    if (!usable(a, b)) return refuse("the surface has no two buffers", (int)a, (int)b);
  }
  phys[0] = a; phys[1] = b;
  for (int i = 0; i < 2; i++) {
    u32 at = 0;
    f.view_make(window[i].body); view_built[i] = 1;
    ok = f.view(window[i].body, phys[i], BYTES, &at);
    view_open[i] = ok == 1;
    if (!whole(&window[i])) return refuse("the memory object is larger than expected", i, ok);
    if (ok != 1 || !at || at == 0xFFFFFFFFu) return refuse("a buffer cannot be seen", ok, (int)at);
    if (!writable((u8 *)(size_t)at)) return refuse("a buffer is not all there", i, (int)at);
    mem[i] = (u8 *)(size_t)at;                         /* only now is it written to, by anything here */
  }
  if (mem[0] < mem[1] ? (u32)(mem[1] - mem[0]) < BYTES : (u32)(mem[0] - mem[1]) < BYTES) return refuse("the two buffers are one", (int)(size_t)mem[0], (int)(size_t)mem[1]);
  black(mem[0]); black(mem[1]);
  opened_at = GetTickCount();
  state = 1;
  LOG("[surface] the driver display is ours: %dx%d, buffers %x and %x%s", w, h, a, b, early ? ", shown at once: it had no memory before" : "");
  log_flush();
  return 1;
}

void clusterout_close(void)
{
  if (state > 0) {
    u32 ms = GetTickCount() - opened_at;
    give_back();
    mark(0);                                           /* closed in good order: nothing has gone wrong */
    LOG("[surface] the driver display is the car's again, after %u pictures in %u s", pictures, ms / 1000);
    log_flush();
  }
  state = 0;
}

/* ---- the picture: BT.601, 16 to 235, into blue, green, red and an unused byte ---- */
static int t_y[256], t_rv[256], t_gu[256], t_gv[256], t_bu[256];
static u8 t_clamp[1536];                               /* of -512 to 1023: blue reaches -277 and 535 */
static int tables;
static void make_tables(void)
{
  for (int i = 0; i < 256; i++) {
    t_y[i] = 298 * (i - 16) + 128; t_rv[i] = 409 * (i - 128); t_gu[i] = -100 * (i - 128); t_gv[i] = -208 * (i - 128); t_bu[i] = 516 * (i - 128);
  }
  for (int i = 0; i < 1536; i++) t_clamp[i] = (u8)(i < 512 ? 0 : i > 767 ? 255 : i - 512);
  tables = 1;
}
#define POINT(y, u, v) (0xFF000000u | (u32)t_clamp[((t_y[y] + t_rv[v]) >> 8) + 512] << 16 | (u32)t_clamp[((t_y[y] + t_gu[u] + t_gv[v]) >> 8) + 512] << 8 | t_clamp[((t_y[y] + t_bu[u]) >> 8) + 512])

static struct {
  int pw, ph, cx, cy, cw, ch;                          /* what it was worked out for */
  int ox, oy, ow, oh;                                  /* where on the display the part goes: all of it, in its own shape */
  u32 step_x, step_y;                                  /* of the source per point of the display, in 1/65536 */
  int exact, by_16;                                    /* point for point; and so that convert.c can do it, sixteen at a time */
  u16 sx[W]; u8 fx[W];
  u32 turn, done[2];                                   /* the edges beside the picture are made black once per buffer */
} g;
static u32 line[W] __attribute__((aligned(64)));

static u32 place(u32 i, u32 step, int most, u32 *part)  /* the source point for point i of the display, and how far towards the next, in 1/256 */
{
  u32 at = i * step + (step >> 1);
  at = at < 32768 ? 0 : at - 32768;
  u32 s = at >> 16;
  *part = at >> 8 & 255;
  if (s >= (u32)most - 1) { s = (u32)most - 1; *part = 0; }
  return s;
}

static void lay_out(const cluster_picture *p, int cx, int cy, int cw, int ch)
{
  g.pw = p->w; g.ph = p->h; g.cx = cx; g.cy = cy; g.cw = cw; g.ch = ch;
  g.ow = W; g.oh = H;
  if ((u32)cw * H > (u32)ch * W) g.oh = (int)((u32)ch * W / (u32)cw) & ~1; else g.ow = (int)((u32)cw * H / (u32)ch) & ~1;
  if (g.ow < 2) g.ow = 2;
  if (g.oh < 2) g.oh = 2;
  g.ox = (W - g.ow) / 2; g.oy = (H - g.oh) / 2;
  g.step_x = ((u32)cw << 16) / (u32)g.ow; g.step_y = ((u32)ch << 16) / (u32)g.oh;
  g.exact = g.step_x == 65536 && g.step_y == 65536;
  g.by_16 = g.exact && !(cx & 1) && !(g.ow & 15);
  for (int x = 0; x < g.ow; x++) { u32 part; g.sx[x] = (u16)(cx + (int)place((u32)x, g.step_x, cw, &part)); g.fx[x] = (u8)part; }
  g.turn++;
  LOG("[surface] a part of %dx%d at %d,%d of a picture of %dx%d goes to %dx%d at %d,%d%s", cw, ch, cx, cy, p->w, p->h, g.ow, g.oh, g.ox, g.oy, g.exact ? ", point for point" : "");
}

static void paint(const cluster_picture *p, u8 *to, int edges)
{
  if (edges) for (int i = 0; i < W; i++) line[i] = (u32)BLACK;
  for (int r = 0; edges && r < H; r++) if (r < g.oy || r >= g.oy + g.oh) copy_fast(to + r * W * 4, line, W * 4);
  for (int r = 0; r < g.oh; r++) {
    u32 fy;
    int sy = g.cy + (int)place((u32)r, g.step_y, g.ch, &fy);
    const u8 *y0 = p->y + sy * p->y_row, *y1 = fy ? y0 + p->y_row : y0;
    const u8 *u = p->u + (sy >> 1) * p->uv_row, *v = p->v + (sy >> 1) * p->uv_row;
    u32 *out = line + g.ox;
    if (g.by_16) row_to_bgra(out, y0 + g.cx, u + (g.cx >> 1), v + (g.cx >> 1), g.ow);
    else if (g.exact) {
      for (int x = 0; x < g.ow; x++) { int s = g.cx + x; out[x] = POINT(y0[s], u[s >> 1], v[s >> 1]); }
    } else {
      for (int x = 0; x < g.ow; x++) {
        u32 s = g.sx[x], fx = g.fx[x], n = fx ? s + 1 : s;
        u32 top = y0[s] * (256 - fx) + y0[n] * fx, low = y1[s] * (256 - fx) + y1[n] * fx;
        u32 l = (top * (256 - fy) + low * fy + 32768) >> 16;
        out[x] = POINT(l, u[s >> 1], v[s >> 1]);
      }
    }
    strip_row(g.oy + r, line, g.ox, g.ox + g.ow);
    if (edges) copy_fast(to + (g.oy + r) * W * 4, line, W * 4);     /* with the black beside it */
    else copy_fast(to + ((g.oy + r) * W + g.ox) * 4, out, (size_t)g.ow * 4);
  }
}

static int surprise(const char *why, int a, int b)
{
  LOGE("[surface] %s (%x, %x) after %u pictures: the driver display is given back", why, a, b, pictures);
  give_back();
  state = -1;
  log_flush();
  return 0;
}

int clusterout_draw(const cluster_picture *p, int crop_x, int crop_y, int crop_w, int crop_h)
{
  if (state <= 0) return 0;
  if (!p || !p->y || !p->u || !p->v || p->w < 16 || p->h < 16 || p->w > 4096 || p->h > 4096 || p->y_row < p->w || p->uv_row < (p->w + 1) / 2)
    return surprise("a picture that cannot be", p ? p->w : 0, p ? p->h : 0);
  if (crop_w <= 0 || crop_h <= 0) { crop_x = crop_y = 0; crop_w = p->w; crop_h = p->h; }
  if (crop_x < 0 || crop_y < 0 || crop_w < 16 || crop_h < 16 || crop_x > p->w - crop_w || crop_y > p->h - crop_h)
    return surprise("a part outside its picture", crop_x << 16 | crop_w, crop_y << 16 | crop_h);
  if (!tables) make_tables();
  if (p->w != g.pw || p->h != g.ph || crop_x != g.cx || crop_y != g.cy || crop_w != g.cw || crop_h != g.ch) lay_out(p, crop_x, crop_y, crop_w, crop_h);

  u32 hidden = f.back(surface.body);
  int i = hidden == phys[0] ? 0 : hidden == phys[1] ? 1 : -1;
  if (i < 0) return surprise("the surface has other memory now", (int)hidden, (int)phys[0]);
  if (f.front(surface.body) == hidden) {               /* never into the buffer that is on the display */
    if (++skipped >= SKIP_MOST) return surprise("the surface shows the buffer it wants drawn", (int)hidden, (int)skipped);
    return 1;
  }
  skipped = 0;
  if (pictures && f.front(surface.body) != ours) sum.others++;
  u32 t = GetTickCount(), painted;
  paint(p, mem[i], g.done[i] != g.turn);
  painted = GetTickCount() - t;
  g.done[i] = g.turn;
  if (!shown) { f.show(surface.body, 0); shown = 1; }
  t = GetTickCount();
  f.flip(surface.body, 0, 0);
  f.flipped(surface.body);
  t = GetTickCount() - t;
  if (!whole(&surface)) return surprise("the surface object is larger than expected", 0, 0);
  if (t < SLOW_MS) slow = 0;
  else if (++slow >= SLOW_MOST) return surprise("the display takes too long to change buffers: another program may be drawing there", (int)t, (int)slow);
  if (!pictures++) LOG("[surface] the first picture is on the driver display, %u ms to change buffers", t);
  ours = hidden;
  sum.paint += painted; sum.flip += t;
  if (painted > sum.paint_most) sum.paint_most = painted;
  if (t > sum.flip_most) sum.flip_most = t;
  if (++sum.n == 300) {
    LOGD("[surface] the last 300 pictures: painting %u ms on average, %u at most; changing buffers %u, %u; %u times somebody else had changed them", sum.paint / 300, sum.paint_most, sum.flip / 300, sum.flip_most, sum.others);
    memset(&sum, 0, sizeof sum);
  }
  if (!proven && pictures >= PROOF_PICTURES && GetTickCount() - opened_at >= PROOF_MS) { proven = 1; mark(0); LOG("[surface] %u pictures in %u s: the driver display works here", pictures, PROOF_MS / 1000); }
  return 1;
}
