/* map.c - the phone's second, small picture: the map that Android Auto draws for a driver display.
 * It is decoded here on the processor (clusterdec.c, FFmpeg's decoder with its code for ARM), so that the car's own decoder stays the big
 * picture's alone. The phone sends no more than a few pictures ahead of the answers it gets, and the answers set the pace:
 *   live (driver_display_map = 3): every picture is answered as soon as it is decoded, and goes to plane.c. If more are waiting by then, only
 *     the newest is drawn, so the map does not fall behind.
 *   still (1 or 2): two a second, or fewer on a slow unit, a ninth of one core's time at most; src/dim.c takes the picture from here.
 * With the switch off, none of this is started and the phone hears nothing of it. On an IHU 3.0 the live map is cluster.c's. */
#include "cluster.h"

#define QUEUE_MOST (1024 * 1024u)
#define PACE 400                                       /* ms between two pictures at the least */
#define SLOW 33                                        /* ms: a unit that needs longer for a live picture gets a rest after each */
#define ASK_MOST 15                                    /* so often is a whole picture asked for in vain, two seconds apart */
typedef struct part { struct part *next; u32 n, at; int config; u8 data[4]; } part;

static lock lk;
static HANDLE work;
static part *first, *last;
static u32 waiting;                                    /* bytes in the queue */
static int lost;                                       /* pictures are left out until the next whole one */
static int unpaid, asking;                             /* those left out are answered as well, or the phone waits for ever; and a whole one is asked for */
static volatile int stream, on;                        /* stream: counts the beginnings and ends */
static u8 bmp[MAP_BYTES];                              /* the newest picture */
static int ready, fresh;
static u8 settings_of[256];                            /* the stream's settings, for a decoder that starts anew */
static u32 settings_n;
static volatile int drawing;                           /* plane.c has the display */

static void drop_all(void)                             /* with the lock */
{
  while (first) { part *p = first; first = p->next; ihu_free(p); }
  last = 0; waiting = 0;
}

/* ---- from the phone's thread ---- */
static int whole(const u8 *p, u32 n)                   /* the settings, or a picture that needs no other */
{
  for (u32 i = 0; i + 3 < n && i < 200; i++) if (!p[i] && !p[i + 1] && p[i + 2] == 1) { int t = p[i + 3] & 31; if (t == 5 || t == 7) return 1; if (t == 1) return 0; }
  return 0;
}

void map_push(const u8 *p, u32 n, int config)
{
  int told = 0;
  if (!work) return;
  part *q = n && n < QUEUE_MOST ? ihu_alloc(sizeof(part) + n) : 0;
  if (q) { q->n = n; q->at = GetTickCount(); q->config = config; memcpy(q->data, p, n); }
  lock_in(&lk);
  if (config && n <= sizeof settings_of) { memcpy(settings_of, p, n); settings_n = n; }
  if (lost && q && whole(p, n)) lost = asking = 0;
  u32 had = waiting;
  if (!on || lost || !q || waiting + n > QUEUE_MOST) {
    if (on) { if (!lost) { lost = 1; told = 1; } unpaid++; asking = 1; }
    if (q) ihu_free(q);
    q = 0;
  } else { if (last) last->next = q; else first = q; last = q; waiting += n; }
  lock_out(&lk);
  if (told) LOGE("[map] a picture of %u bytes is left out, and those until the next whole one: %u bytes are waiting, %s", n, had, had + n > QUEUE_MOST ? "too many" : "no memory");
  SetEvent(work);
}

/* ---- the picture ---- */
static void le(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static u8 clip(int v) { return (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }

/* the square in the middle, each point the mean of SHRINK x SHRINK; returns whether there is anything on it */
static int take(const cluster_picture *p)
{
  static u8 next[MAP_BYTES];
  const u8 *y = p->y, *u = p->u, *v = p->v;
  const u32 w = (u32)p->w, h = (u32)p->h, row = (u32)p->y_row, uv = (u32)p->uv_row;
  u32 x0 = (w - MAP_VIEW) / 2, y0 = (h - MAP_VIEW) / 2, lit = 0, moved = 0;
  enum { SHRINK = MAP_VIEW / MAP_SIDE };
  if (w < MAP_VIEW || h < MAP_VIEW) return -1;
  next[0] = 'B'; next[1] = 'M'; le(next + 2, MAP_BYTES); le(next + 6, 0); le(next + 10, 54);
  le(next + 14, 40); le(next + 18, MAP_SIDE); le(next + 22, MAP_SIDE); le(next + 26, 1 | 24 << 16); le(next + 30, 0); le(next + 34, MAP_BYTES - 54); le(next + 38, 2835); le(next + 42, 2835); le(next + 46, 0); le(next + 50, 0);
  for (u32 r = 0; r < MAP_SIDE; r++) {
    u8 *q = next + 54 + (MAP_SIDE - 1 - r) * MAP_SIDE * 3;
    const u8 *was = bmp + (q - next);
    for (u32 c = 0; c < MAP_SIDE; c++, q += 3, was += 3) {
      u32 px = x0 + c * SHRINK, py = y0 + r * SHRINK, sy = 0, su = 0, sv = 0;
      for (u32 j = 0; j < SHRINK; j++) { const u8 *a = y + (py + j) * row + px; for (u32 i = 0; i < SHRINK; i++) sy += a[i]; }
      for (u32 j = 0; j < SHRINK / 2; j++) for (u32 i = 0; i < SHRINK / 2; i++) { u32 at = (py / 2 + j) * uv + px / 2 + i; su += u[at]; sv += v[at]; }
      int l = 298 * ((int)(sy / (SHRINK * SHRINK)) - 16) + 128, b = (int)(su / (SHRINK * SHRINK / 4)) - 128, d = (int)(sv / (SHRINK * SHRINK / 4)) - 128;
      q[0] = clip((l + 516 * b) >> 8); q[1] = clip((l - 100 * b - 208 * d) >> 8); q[2] = clip((l + 409 * d) >> 8);
      lit += q[0] > 24 || q[1] > 24 || q[2] > 24;
      for (int k = 0; k < 3; k++) moved += (u32)(q[k] > was[k] ? q[k] - was[k] : was[k] - q[k]);
    }
  }
  int any = lit > MAP_SIDE * MAP_SIDE / 50;            /* before the phone draws, and if it draws no map, all is black */
  lock_in(&lk);
  if (any && (!ready || moved > MAP_SIDE * MAP_SIDE * 3)) { memcpy(bmp, next, sizeof bmp); fresh = 1; }     /* else the car would get the same once more */
  ready = any;
  lock_out(&lk);
  return any;
}

/* before the phone draws, and if it draws no map, all is black */
static int lit(const cluster_picture *p)
{
  const u8 *y = p->y;
  u32 n = 0, all = 0, w = (u32)p->w, h = (u32)p->h, row = (u32)p->y_row;
  for (u32 r = 8; r < h; r += 16) for (u32 c = 8; c < w; c += 16) { all++; n += y[r * row + c] > 36; }
  return n > all / 50;
}

/* 1: on the driver display, 0: there is nothing to draw, -1: not this way */
static int is_live(void) { return g_set.map == MAP_LIVE && session_map_wide(); }
static int live(const cluster_picture *p)
{
  if (!is_live()) { if (drawing) { plane_close(); drawing = 0; } return -1; }
  int any = lit(p), was = drawing;
  drawing = any && plane_draw(p, cluster_turn());
  if (was && !any) plane_close();
  if (drawing) { lock_in(&lk); ready = 0; lock_out(&lk); }      /* the cover stays beside it */
  return drawing ? 1 : any ? -1 : 0;
}

void map_end(void)                                     /* the app closes: wipe the display, but do not hang on a driver that does not answer */
{
  plane_stop();
  map_start(0);
  for (int i = 0; i < 100 && plane_busy(); i++) Sleep(10);
}

int map_shown(void) { return ready; }
int map_take(u8 *to)                                   /* 1: a new one */
{
  if (!work) return 0;
  lock_in(&lk);
  int r = ready && fresh;
  if (r) { memcpy(to, bmp, sizeof bmp); fresh = 0; }
  lock_out(&lk);
  return r;
}

/* ---- the thread ---- */
static struct { u32 since, came, shown, skipped, decode, decode_most, draw, draw_most, late, gap, last; } sum;     /* of the last five seconds */
static void tell(u32 now)
{
  u32 ms = now - sum.since, last = sum.last, n = sum.came ? sum.came : 1, d = sum.shown ? sum.shown : 1;
  if (sum.came) LOGD("[map] last %u ms: %u pictures came, %u shown, %u passed over; decoding %u ms on average, %u at most; drawing %u, %u; the longest from its arrival to the display %u ms, between two on the display %u ms",
                     ms, sum.came, sum.shown, sum.skipped, sum.decode / n, sum.decode_most, sum.draw / d, sum.draw_most, sum.late, sum.gap);
  memset(&sum, 0, sizeof sum);
  sum.since = now; sum.last = last;
}

static DWORD map_thread(void *unused)
{
  int dec = 0, seen = -1, empty = -1, off = 0, asked = 0, passed = 0;      /* off: it does not work in this session */
  u32 pictures = 0, due = 0, owed = 0, most = 0, asked_at = 0;
  (void)unused;
  touch_stack(40);
  for (;;) {
    u32 now = GetTickCount();
    lock_in(&lk);
    part *p = first;
    if (seen != stream) p = 0;
    if (p) { first = p->next; if (!first) last = 0; waiting -= p->n; }
    int more = first != 0, ask = asking;
    if (seen == stream && unpaid) { owed += (u32)unpaid; unpaid = 0; }
    lock_out(&lk);
    if (seen != stream) {
      seen = stream;
      if (dec) { tell(now); LOG("[map] ended after %u pictures, the slowest took %u ms", pictures, most); clusterdec_close(); dec = 0; }
      plane_close(); plane_forget(); drawing = 0;
      pictures = owed = most = 0; asked = off = passed = 0; empty = -1; due = GetTickCount();
      memset(&sum, 0, sizeof sum); sum.since = due;
      continue;
    }
    if (ask && !off && (!asked || now - asked_at >= 2000)) {      /* a whole one is needed */
      if (asked++ >= ASK_MOST) {
        LOGE("[map] it is given up for this session: no whole picture comes");
        off = 1; if (dec) clusterdec_close();
        dec = 0; plane_close(); drawing = 0;
        lock_in(&lk); ready = asking = 0; lock_out(&lk);
        session_map(0);
      } else { asked_at = now; session_map_again(); }
    }
    if (owed && (int)(now - due) >= 0) { session_map_done((int)owed); owed = 0; }
    if (!p) { WaitForSingleObject(work, owed ? (due - now < PACE * 10 ? due - now : 1) : ask ? 200 : 1000); continue; }
    owed++;
    if (sum.since && now - sum.since >= 5000) tell(now);
    if (!dec && !off) {
      dec = clusterdec_open();
      if (!dec) { LOGE("[map] no memory for its decoder"); off = 1; }
      else if (!p->config) {
        static u8 s[256];
        cluster_picture none;
        lock_in(&lk); u32 n = settings_n; memcpy(s, settings_of, n); lock_out(&lk);
        if (n) clusterdec_push(s, n, &none);
      }
    }
    if (p->config) { char h[120]; LOG("[map] the stream's settings, %u bytes: %s", p->n, hex_text(h, sizeof h, p->data, p->n, 24)); }
    cluster_picture pic;
    u32 t = GetTickCount(), came = p->at;
    int r = dec ? clusterdec_push(p->data, p->n, &pic) : 0;
    ihu_free(p);
    due = now = GetTickCount();
    if (r < 0) { lock_in(&lk); if (seen == stream) asking = 1; lock_out(&lk); continue; }
    if (!r) continue;
    lock_in(&lk); if (!lost) asking = 0; lock_out(&lk);
    asked = 0;
    u32 took = now - t;
    sum.came++; sum.decode += took; if (took > sum.decode_most) sum.decode_most = took;
    const int alive = is_live() && drawing;              /* not while the still one stands in for it */
    if (alive && took <= SLOW) { session_map_done((int)owed); owed = 0; }      /* the next one comes while this one is drawn */
    if (alive && more && passed < 2) { passed++; sum.skipped++; pictures++; continue; }      /* a newer one is here already */
    passed = 0;
    int any = live(&pic);
    if (any < 0) any = take(&pic);
    if (any != empty) { empty = any; LOG("[map] %dx%d: %s", pic.w, pic.h, any > 0 ? "there is a map" : any ? "too small" : "nothing is drawn on it"); }
    u32 end = GetTickCount(), drew = end - now;
    t = end - t;
    if (drawing) {
      sum.shown++; sum.draw += drew;
      if (drew > sum.draw_most) sum.draw_most = drew;
      if (end - came > sum.late) sum.late = end - came;
      if (sum.last && end - sum.last > sum.gap) sum.gap = end - sum.last;
      sum.last = end;
    }
    if (t > most) most = t;
    if (pictures++ < 3 || pictures % 1000 == 0) LOG("[map] picture %u took %u ms", pictures, t);
    if (drawing) due = took > SLOW ? end + took / 2 : end;
    else due = end + (t * 8 < PACE ? PACE : t * 8 > 3000 ? 3000 : t * 8);
  }
  return 0;
}

void map_start(int start)                              /* a stream begins or ends */
{
  if (start && !work) {
    lock_init(&lk);
    work = CreateEventW(0, 0, 0, 0);
    if (!work || !thread_start("map", map_thread, 0, 0, 251)) { work = 0; return; }
  }
  if (!work || (!start && !on)) return;
  lock_in(&lk);
  drop_all();
  on = start; ready = fresh = lost = unpaid = asking = 0; stream++;
  lock_out(&lk);
  SetEvent(work);
}
