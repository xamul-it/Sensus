/* cluster.c - the way of the driver display's map from the phone's thread to the decoder: a short queue, and one thread that decodes
 * and draws, less urgent than all that the main picture needs. See cluster.h.
 *
 * A part of the stream only makes sense after the one before it. So when one is lost, all are, up to the next whole picture, which
 * the phone is asked for. Every part is confirmed to the phone, the lost ones too, but only by the thread, as soon as it is decoded:
 * the next one comes while this one is drawn. When the decoder does not keep up, the phone sends less; when the drawing does not,
 * all are decoded, but what is late is not drawn. With a slow decoder that would win nothing: there every picture is drawn. */
#include "cluster.h"
#include "strip.h"

#define SLOTS 8                                        /* more than the phone sends ahead, see session.c */
#define PART_MOST (1024u * 1024)
#define LATE_MOST 2                                    /* so many may be passed over before one is drawn all the same */
#define LATE_MS 50                                     /* from its arrival until it is decoded */
static struct { u8 *p; u32 n, cap, stream, at; int whole; } slot[SLOTS];
static u32 slot_in, slot_out;

static lock lk;
static HANDLE work;
static int on, blind, asking;                          /* blind: up to the next whole picture; asking: which the phone is to send */
static u32 stream, owed, lost;                         /* stream: counts cluster_start; owed: parts to be confirmed */
static struct { int x, y, w, h; } crop;
static u8 config[1024];                                /* the stream's settings: they go in front of every whole picture */
static u32 config_n;

static int is_whole(const u8 *p, u32 n)                /* the first slice belongs to a picture that needs no other */
{
  for (u32 i = 0; i + 3 < n; i++) if (!p[i] && !p[i + 1] && p[i + 2] == 1) {
    int kind = p[i + 3] & 31;
    if (kind == 5 || kind == 1) return kind == 5;
    i += 3;
  }
  return 0;
}

/* ---- from the phone's thread: only a copy ---- */
static int store(const u8 *p, u32 n, int whole)
{
  u32 i = slot_in % SLOTS, front = whole ? config_n : 0, all = front + n;
  if (slot_in - slot_out >= SLOTS || n > PART_MOST) return 0;
  if (slot[i].cap < all) {
    u32 cap = (all + 32768) & ~32767u;
    if (slot[i].p) ihu_free(slot[i].p);
    slot[i].p = ihu_alloc(cap);
    slot[i].cap = slot[i].p ? cap : 0;
    if (!slot[i].p) return 0;
  }
  memcpy(slot[i].p, config, front);
  copy_fast(slot[i].p + front, p, n);
  slot[i].n = all; slot[i].whole = whole; slot[i].stream = stream; slot[i].at = GetTickCount();
  slot_in++;
  return 1;
}

void cluster_push(const u8 *p, u32 n, u32 ts, int is_config)
{
  (void)ts;
  if (!work) return;
  lock_in(&lk);
  if (!on) ;
  else if (is_config) {
    if (n <= sizeof config) { memcpy(config, p, n); config_n = n; } else LOGE("[cluster] settings too large: %u bytes", n);
    owed++;
  } else {
    int whole = is_whole(p, n);
    if ((!blind || whole) && store(p, n, whole)) { if (whole) blind = asking = 0; }
    else {
      if (!blind) LOGE("[cluster] a part of %u bytes is lost: the map is not drawn fast enough", n);
      blind = asking = 1;
      lost++; owed++;
    }
  }
  lock_out(&lk);
  SetEvent(work);
}

/* ---- the thread ---- */
int cluster_turn(void)                                 /* our own sign, when the phone has been told to leave its card out */
{
  static ui_state u;
  static int told;
  session_ui(&u);
  int on = u.guiding && session_turn_ours(), w = strip_set(on ? u.sign : 0, on ? u.distance : "", on ? u.turn : "");
  if (w && !told) { told = 1; LOG("[cluster] the next turn is shown by us, over the map"); }
  return w;
}
static volatile int decoding, showing, tried;          /* what is open, set by the thread only. tried: the display was asked for */
static void shut(void)
{
  if (showing || tried) clusterout_close();            /* also after a refusal, or it would stay refused */
  if (decoding) clusterdec_close();
  if (decoding || showing) LOG("[cluster] closed");
  decoding = showing = tried = 0;
}

static void give_up(u32 of, const char *why)           /* for this session; the next one tries again */
{
  lock_in(&lk);
  int still = on && stream == of, left = (int)(owed + slot_in - slot_out);
  if (still) on = 0;
  lock_out(&lk);
  if (!still) return;
  LOGE("[cluster] no map on the driver display in this session: %s", why);
  shut();
  session_map_done(left);
  session_map_over();
}

static void broken_off(void)                           /* on from the next whole picture, which may be waiting already */
{
  lock_in(&lk);
  int comes = 0;
  for (u32 i = slot_out + 1; i != slot_in; i++) comes |= slot[i % SLOTS].whole;
  if (!comes) blind = asking = 1;
  lock_out(&lk);
}

static DWORD cluster_thread(void *unused)
{
  static struct { u32 since, came, shown, late, decode, decode_most, draw, draw_most; } sum;
  u32 last = 0, asked_at = 0, fed = 0, bad = 0, passed = 0, drew = 0;
  int skip = 1, asked = 0;
  (void)unused;
  touch_stack(32);
  for (;;) {
    WaitForSingleObject(work, 250);
    for (;;) {
      cluster_picture pic;
      lock_in(&lk);
      u32 i = slot_out % SLOTS, now = stream, pay = owed, gone = lost;
      int have = slot_in != slot_out, run = on, ask = asking, x = crop.x, y = crop.y, w = crop.w, h = crop.h;
      owed = 0;
      lock_out(&lk);
      if (now != last) { last = now; skip = 1; asked = 0; fed = bad = passed = drew = 0; memset(&sum, 0, sizeof sum); sum.since = GetTickCount(); }
      if (!run) shut();
      else {
        if (pay) session_map_done((int)pay);
        if (ask && (!asked || GetTickCount() - asked_at >= 2000)) { asked = 1; asked_at = GetTickCount(); LOG("[cluster] the phone is asked for a whole picture, %u parts were lost so far", gone); session_map_again(); }
      }
      if (!have) break;
      /* the slot is ours until slot_out moves on */
      int done = 0;                                    /* the slot has been given back, and the phone has its answer */
      if (slot[i].whole) skip = 0;
      if (run && slot[i].stream == now) {
        const char *why = 0;
        if (!skip) {
          u32 t = GetTickCount();
          int r = decoding || (decoding = clusterdec_open()) ? clusterdec_push(slot[i].p, slot[i].n, &pic) : 0;
          if (!decoding) why = "its decoder cannot be opened";
          else if (r < 0) { skip = 1; broken_off(); if (++bad > 5) why = "its decoder does not get on with the stream"; else LOGE("[cluster] the decoder needs a whole picture"); }
          else if (r) {
            bad = fed = 0;
            u32 drawn = GetTickCount();
            int late = drawn - slot[i].at > LATE_MS && drew > drawn - t;     /* and it is the drawing that takes the time */
            sum.came++; sum.decode += drawn - t; if (drawn - t > sum.decode_most) sum.decode_most = drawn - t;
            lock_in(&lk); int newer = ++slot_out != slot_in && slot[slot_out % SLOTS].stream == now; lock_out(&lk);
            done = 1;
            session_map_done(1);
            if (newer && late && showing && passed < LATE_MOST) { passed++; sum.late++; continue; }
            passed = 0;
            if (!showing && !(tried = 1, showing = clusterout_open())) why = "the display cannot be had";
            else if (cluster_turn(), !clusterout_draw(&pic, x, y, w, h)) why = "it cannot be drawn";
            drawn = GetTickCount() - drawn;
            drew = drawn;
            sum.shown++; sum.draw += drawn; if (drawn > sum.draw_most) sum.draw_most = drawn;
          } else if (++fed > 90) why = "nothing comes out of its decoder";
          if (sum.shown && GetTickCount() - sum.since >= 5000) {
            LOGD("[cluster] last %u ms: %u pictures came, %u shown, %u passed over; decoding %u ms on average, %u at most; drawing %u, %u; %u parts were lost so far",
                 GetTickCount() - sum.since, sum.came, sum.shown, sum.late, sum.decode / sum.came, sum.decode_most, sum.draw / sum.shown, sum.draw_most, gone);
            memset(&sum, 0, sizeof sum); sum.since = GetTickCount();
          }
        }
        if (why) give_up(now, why); else if (!done) session_map_done(1);
      }
      if (!done) { lock_in(&lk); slot_out++; lock_out(&lk); }
    }
  }
  return 0;
}

/* ---- */
void cluster_start(int width, int height, int x, int y, int w, int h)
{
  if (!work) {
    lock_init(&lk);
    work = CreateEventW(0, 0, 0, 0);
    thread_start("driver display's map", cluster_thread, 0, 256 * 1024, 252);     /* the main picture's have 246, the window 251 */
  }
  lock_in(&lk);
  crop.x = x; crop.y = y; crop.w = w; crop.h = h;
  stream++; on = blind = 1; asking = 0; owed = lost = config_n = 0;
  lock_out(&lk);
  LOG("[cluster] a map of %dx%d comes, of which %dx%d from %d,%d is shown", width, height, w, h, x, y);
}

void cluster_stop(void)
{
  if (!work) return;
  lock_in(&lk); on = 0; lock_out(&lk);
  SetEvent(work);
}

void cluster_end(int ms)                               /* the app leaves: waits until the thread has closed, but never longer */
{
  cluster_stop();
  while (work && (decoding || showing || tried) && ms > 0) { Sleep(20); ms -= 20; }
  if (work && (decoding || showing || tried)) LOGE("[cluster] the driver display does not answer: left as it is");
}
