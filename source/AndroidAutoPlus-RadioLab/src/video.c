/* video.c - the unit's own H.264 decoder (Renesas OpenMAX IL, libomxr_core.dll), used the way the unit's DecoderFilterH264.dll
 * uses it, and the pictures it makes, of which only the part inside the phone's margins is kept.
 *
 *   core -> queue -> [decoder thread] -> OMX -> [picture thread]: copy -> one of three pictures -> the drawing thread
 * An IHU 3.0 has no such library. There the unit's own filters make the picture and put it on the unit's video plane (graph30.c):
 * no picture comes back here, and the window is left see-through. Only with the setting decoder_30 = 1 do the pictures come from
 * vdp.c instead, on the decoder thread, and end in the same place as those of OMX; never by itself, as a decoder that fails there
 * may restart the unit.
 *
 * The parameter numbers and structures were read out of the unit's DLLs. Structures are arrays of 32-bit words here. */
#include "unit.h"
#include "graph30.h"

enum { STATE_LOADED = 1, STATE_IDLE = 2, STATE_RUN = 3, CMD_STATE = 0 };
enum { P_VIDEO_INIT = 0x01000004, P_PORT = 0x02000001, P_FORMAT = 0x06000001, P_STORE_UNIT = 0x7F005000 };
enum { FLAG_EOS = 1, FLAG_END_OF_FRAME = 0x10, NV12 = 0x15, TRY_LATER = (int)0x80001011 };

typedef struct {                                       /* OMX_BUFFERHEADERTYPE */
  u32 size, version; u8 *data; u32 room, filled, offset; void *app, *platform, *in_private, *out_private, *mark, *mark_data;
  u32 ticks, pad, time_lo, time_hi, flags, out_port, in_port;
} omx_buffer;
typedef char buffer_check[__builtin_offsetof(omx_buffer, flags) == 0x40 && __builtin_offsetof(omx_buffer, ticks) == 0x30 ? 1 : -1];
typedef struct omx {                                   /* OMX_COMPONENTTYPE */
  u32 size, version; void *component, *app; void *get_version;
  int (*command)(struct omx *, u32, u32, void *);
  int (*get)(struct omx *, u32, void *); int (*set)(struct omx *, u32, void *);
  void *get_config, *set_config, *extension; int (*state)(struct omx *, u32 *); void *tunnel, *use;
  int (*allocate)(struct omx *, omx_buffer **, u32, void *, u32); int (*release)(struct omx *, u32, omx_buffer *);
  int (*empty)(struct omx *, omx_buffer *); int (*fill)(struct omx *, omx_buffer *);
} omx;
typedef char omx_check[__builtin_offsetof(omx, command) == 0x14 && __builtin_offsetof(omx, allocate) == 0x38 && __builtin_offsetof(omx, empty) == 0x40 ? 1 : -1];

/* ---- what is asked for ---- */
static struct { int w, h, x, y, cw, ch; } want, now;       /* now: what the open decoder was opened for */
static volatile int asked, wanted;                     /* asked: counts video_start and video_stop; wanted: 1 after a start */
static lock lk;
static HANDLE work, room, state_event, filled_event;
volatile unsigned video_pictures;

/* ---- the queue from the core ---- */
#define SLOTS 24
static struct { u8 *p; u32 n, cap, ts; int config; } slot[SLOTS];
static u32 slot_in, slot_out, slots_full;

/* ---- the pictures ---- */
static u8 *picture[3];
static u32 picture_room;
static int pic_w, pic_h, newest = -1, showing = -1, is_fresh, picture_mode;
static volatile int taking;                            /* the picture thread has a buffer of the decoder in its hands */

void video_push(const u8 *p, u32 n, u32 ts, int config)
{
  lock_in(&lk);
  if (slot_in - slot_out >= SLOTS || !wanted) {
    if (slots_full++ < 5) LOGE("[video] a picture is lost: %s", wanted ? "the decoder does not keep up" : "nothing is started");
    lock_out(&lk);
    return;
  }
  u32 i = slot_in % SLOTS;
  if (slot[i].cap < n) {
    u32 cap = (n + 65536) & ~65535u;
    if (slot[i].p) ihu_free(slot[i].p);
    slot[i].p = ihu_alloc(cap);
    slot[i].cap = slot[i].p ? cap : 0;
  }
  if (slot[i].cap >= n) { copy_fast(slot[i].p, p, n); slot[i].n = n; slot[i].ts = ts; slot[i].config = config; slot_in++; }
  else LOGE("[video] no memory for a picture of %u bytes", n);
  lock_out(&lk);
  SetEvent(work);
}

/* ---- the decoder ---- */
static struct {
  HANDLE dll; int (*init)(void), (*deinit)(void), (*get)(omx **, const char *, void *, void *), (*release)(omx *), (*log_mode)(u32);
} lib;
static omx *dec;
static int other;                                      /* the 3.0's decoder is the one that is open */
static int plane;                                      /* the 3.0's own filters are: the picture is on the unit's video plane */
static volatile u32 at_state;
static volatile int broken;                            /* errors since the last picture */
#define PORT_WORDS 24
static u32 port[2][PORT_WORDS];
static u32 first_port;
#define MOST 32
static omx_buffer *in_all[MOST], *out_all[MOST];
static omx_buffer *in_free[MOST], *out_full[64];
static volatile u32 in_put, in_got, out_put, out_got;
static u32 fed, fed_bytes, ready_told;

static int on_omx_event(omx *h, void *app, u32 event, u32 a, u32 b, void *p)
{
  (void)h; (void)app; (void)p;
  if (event == 0) { LOGD("[video] done: command %u, %u", a, b); if (a == CMD_STATE) { at_state = b; SetEvent(state_event); } }
  else if (event == 1) { LOGE("[video] the decoder reports error %x (%u)", a, b); if (a != 0x80001005u) broken++; }
  else if (event == 3) LOG("[video] the decoder has new settings for port %u (%x)", a, b);
  else LOGD("[video] decoder event %u: %x %x", event, a, b);
  return 0;
}
static int on_emptied(omx *h, void *app, omx_buffer *b) { (void)h; (void)app; lock_in(&lk); in_free[in_put++ % MOST] = b; lock_out(&lk); SetEvent(room); return 0; }
static int on_filled(omx *h, void *app, omx_buffer *b) { (void)h; (void)app; lock_in(&lk); out_full[out_put++ % 64] = b; lock_out(&lk); SetEvent(filled_event); return 0; }
static void *const callbacks[3] = { (void *)on_omx_event, (void *)on_emptied, (void *)on_filled };

static int go_to(u32 state, const char *name)
{
  ResetEvent(state_event);
  int e = dec->command(dec, CMD_STATE, state, 0);
  LOGD("[video] to state %s: %x", name, e);
  return e;
}
static int reached(u32 state, const char *name)
{
  for (u32 t = GetTickCount(); GetTickCount() - t < 2000; ) { if (at_state == state) return 1; WaitForSingleObject(state_event, 50); }
  LOGE("[video] the decoder does not reach the state %s", name);
  return 0;
}

static void show_port(const char *when, const u32 *p)
{
  LOG("[video] port %u, %s: %u buffers (at least %u) of %u bytes, %ux%u, row %d, rows %u, coding %x, colour %x", p[2], when, p[4], p[5], p[6], p[12], p[13], (int)p[14], p[15], p[19], p[20]);
}

static int shut(void)
{
  if (plane) { plane = 0; LOG("[video] letting the unit's filters go, %u pictures were given to them, %u kB", fed, fed_bytes >> 10); graph30_close(); return 0; }
  if (other) { other = 0; LOG("[video] closing the decoder, %u pictures were given to it, %u kB", fed, fed_bytes >> 10); vdp_close(); return 0; }
  if (!dec) return 0;
  LOG("[video] closing the decoder, %u pictures were given to it, %u kB", fed, fed_bytes >> 10);
  if (at_state == STATE_RUN && !go_to(STATE_IDLE, "idle")) reached(STATE_IDLE, "idle");
  if (at_state == STATE_IDLE) go_to(STATE_LOADED, "loaded");
  lock_in(&lk); picture_mode = 0; lock_out(&lk);
  for (u32 t = GetTickCount(); taking; Sleep(1)) if (GetTickCount() - t > 1000) { LOGE("[video] the picture thread does not let go of a buffer"); break; }
  for (int i = 0; i < MOST; i++) {
    if (in_all[i]) dec->release(dec, first_port, in_all[i]);
    if (out_all[i]) dec->release(dec, first_port + 1, out_all[i]);
    in_all[i] = out_all[i] = 0;
  }
  reached(STATE_LOADED, "loaded");
  int e = lib.release(dec), f = lib.deinit ? lib.deinit() : 0;
  LOGD("[video] released: %x %x", e, f);
  dec = 0;
  return 0;
}

/* 1: the library of OMX is there with what is needed from it. Without the library this is an IHU 3.0. */
static int omx_library(void)
{
  static int none;
  if (none) return 0;
  if (!lib.dll) {
    HANDLE d = dll_load("libomxr_core.dll");
    if (!d) { none = 1; return 0; }
    lib.init = dll_function(d, "OMX_Init"); lib.deinit = dll_function(d, "OMX_Deinit");
    lib.get = dll_function(d, "OMX_GetHandle"); lib.release = dll_function(d, "OMX_FreeHandle"); lib.log_mode = dll_function(d, "OMXR_SetLogMode");
    __sync_synchronize();                              /* the window's thread asks as well */
    lib.dll = d;
  }
  return lib.init && lib.get && lib.release;
}
static unsigned plane_seen;
int video_plane(void) { return !g_set.decoder_30 && !omx_library() && !lib.dll; }

#define TRY(what, call) do { int e_ = (call); LOGD("[video] " what ": %x", e_); if (e_) { LOGE("[video] " what " failed: %x", e_); return 0; } } while (0)

/* 1: it runs, 0: it does not, -1: the car itself has it */
static int open_decoder(int w, int h)
{
  u32 init[4] = { 16, 0 }, unit[4] = { 16, 0 };
  if (!omx_library()) {
    if (lib.dll) { lib.dll = 0; return 0; }
    broken = 0; fed = fed_bytes = ready_told = 0;
    if (video_plane()) {
      LOG("[video] an IHU 3.0: the unit's own filters and its video plane");
      if (usb_phone() == PHONE_CARS) { LOG("[video] the car's own Android Auto has a phone: its decoder is left alone"); return -1; }
      int r = graph30_open(w, h, now.x, now.cw, g_set.full_w, g_set.full_h);
      plane = r > 0; plane_seen = 0;
      return r;
    }
    LOG("[video] so this may be an IHU 3.0: its own decoder is tried");
    int r = vdp_open(w, h, 30);
    other = r > 0;
    return r;
  }
  if (lib.log_mode) lib.log_mode(0);
  broken = 0; at_state = STATE_LOADED;
  in_put = in_got = out_put = out_got = 0; fed = fed_bytes = ready_told = 0;
  TRY("OMX_Init", lib.init());
  TRY("OMX_GetHandle", lib.get(&dec, "OMX.RENESAS.VIDEO.DECODER.H264", 0, (void *)callbacks));
  if (!dec) return 0;
  TRY("video ports", dec->get(dec, P_VIDEO_INIT, init));
  first_port = init[3];
  LOGD("[video] %u ports from %u", init[2], init[3]);
  for (u32 i = 0; i < 2; i++) {
    u32 *p = port[i];
    memset(p, 0, sizeof port[i]);
    p[0] = 0x60; p[2] = first_port + i;
    TRY("port settings", dec->get(dec, P_PORT, p));
    show_port("as it was", p);
    p[12] = (u32)w; p[13] = (u32)h;
    if (i) { p[14] = (u32)((w + 31) & ~31); p[15] = (u32)((h + 31) & ~31); p[20] = NV12; }
    TRY("port settings wanted", dec->set(dec, P_PORT, p));
  }
  u32 f[7] = { 0x1C, 0, first_port + 1, 0, 0, NV12, 0 };
  int e = dec->set(dec, P_FORMAT, f);
  LOGD("[video] output colour NV12: %x", e);
  unit[2] = first_port;
  e = dec->get(dec, P_STORE_UNIT, unit);
  if (!e) { unit[3] = 0; e = dec->set(dec, P_STORE_UNIT, unit); }
  LOGD("[video] whole pictures at a time: %x", e);
  for (u32 i = 0; i < 2; i++) { port[i][0] = 0x60; port[i][2] = first_port + i; TRY("port settings read back", dec->get(dec, P_PORT, port[i])); show_port("now", port[i]); }
  if (port[0][4] > MOST || port[1][4] > MOST || !port[0][4] || !port[1][4]) { LOGE("[video] a number of buffers that cannot be"); return 0; }

  if (go_to(STATE_IDLE, "idle")) return 0;
  for (u32 k = 0; k < 2; k++) for (u32 i = 0; i < port[k][4]; i++) {
    omx_buffer *b = 0;
    int r = dec->allocate(dec, &b, first_port + k, 0, port[k][6]);
    if (r || !b) { LOGE("[video] buffer %u of port %u: %x", i, first_port + k, r); return 0; }
    if (!i) LOGD("[video] buffers of port %u: header size %x version %x, %u bytes at %x", first_port + k, b->size, b->version, b->room, (u32)b->data);
    (k ? out_all : in_all)[i] = b;
    if (!k) { lock_in(&lk); in_free[in_put++ % MOST] = b; lock_out(&lk); }
  }
  if (!reached(STATE_IDLE, "idle")) return 0;
  if (go_to(STATE_RUN, "running") || !reached(STATE_RUN, "running")) return 0;
  lock_in(&lk); picture_mode = 1; lock_out(&lk);
  for (u32 i = 0; i < port[1][4]; i++) {
    int r = dec->fill(dec, out_all[i]);
    if (r) { LOGE("[video] giving output buffer %u: %x", i, r); return 0; }
  }
  LOG("[video] the decoder runs");
  return 1;
}

static int give_other(const u8 *a, u32 an, const u8 *b, u32 bn);
static omx_buffer *free_input(void)
{
  for (u32 t = GetTickCount(); GetTickCount() - t < 1000; ) {
    omx_buffer *b = 0;
    lock_in(&lk); if (in_got != in_put) b = in_free[in_got++ % MOST]; lock_out(&lk);
    if (b) return b;
    WaitForSingleObject(room, 50);
  }
  LOGE("[video] the decoder has not taken a picture for a second");
  return 0;
}

/* one picture, or the stream's settings and the picture after them: in pieces if it is larger than a buffer */
static int give(const u8 *a, u32 an, const u8 *b, u32 bn, u32 ts)
{
  u32 at = 0, all = an + bn;
  u64 us = (u64)ts * 1000u;
  if (other) { if (!give_other(a, an, b, bn)) return 0; fed++; fed_bytes += all; return 1; }
  if (plane) { if (an) graph30_give(a, an); graph30_give(b, bn); fed++; fed_bytes += all; return 1; }
  while (at < all) {
    omx_buffer *q = free_input();
    if (!q) return 0;
    u32 n = 0;
    while (n < q->room && at < all) {
      const u8 *from = at < an ? a + at : b + (at - an);
      u32 k = at < an ? an - at : all - at;
      if (k > q->room - n) k = q->room - n;
      copy_fast(q->data + n, from, k);
      n += k; at += k;
    }
    q->filled = n; q->offset = 0; q->ticks = 0;
    q->time_lo = (u32)us; q->time_hi = (u32)(us >> 32);
    q->flags = at == all ? FLAG_END_OF_FRAME : 0;
    int e;
    for (int i = 0; (e = dec->empty(dec, q)) == TRY_LATER && i < 100; i++) Sleep(5);
    if (e) {
      LOGE("[video] the decoder does not take %u bytes: %x", n, e);
      lock_in(&lk); in_free[in_put++ % MOST] = q; lock_out(&lk);
      return 0;
    }
  }
  fed++; fed_bytes += all;
  return 1;
}

/* ---- care: this decoder is shared with the car's own programs, and a unit has restarted before while an app was at it ----
 * A small file is written before it is opened, straight to the disk, and taken away when it has run for a while. Is it still there at
 * the next start, then the decoder is left alone until the user wants it all the same: no unit restarts again and again. */
static volatile int hold, ending, closed;               /* closed: what `asked` was when the decoder was last shut */
static int marked;
static void marker(wchar_t *w) { wsprintfW(w, L"%sdecoder.try", g_data); }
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
void video_check(void)
{
  wchar_t w[320];
  graph30_check();
  marker(w);
  if (!ihu_file_exists(w)) return;
  hold = marked = 1;
  LOGE("[video] the last run ended while the decoder was starting: it is left alone until \"Try anyway\" is pressed");
}
void video_dare(void) { LOG("[video] the user wants the decoder all the same"); hold = 0; }

/* The unit's own filters did not do it: all of it is let go, and after a pause it is tried once more in this session. Then it is
 * said, and left at that: no rounds. Gives what `open` is from now on. */
static int plane_fails(int *tries)
{
  LOGE("[video] the unit's filters: %s", graph30_error());
  if (plane) shut(); else graph30_close();
  mark(0);
  if (!(*tries)++) { LOG("[video] all of it is let go; one more try in a moment"); return -4; }
  LOGE("[video] the second try failed as well: no picture until the phone is plugged in again");
  ui_video_bad(3);
  return -5;
}

static u32 gave_at, given;                                      /* pictures that the 3.0's decoder has given since it was opened */
static int collect_other(int patient);

/* ---- the thread that feeds the decoder ---- */
static DWORD decoder(void *unused)
{
  static u8 config[1024];
  u32 config_n = 0, config_all = 0;
  int seen = 0, open = 0, bad = 0, tries = 0;          /* open: 1 it runs, -1 it does not work, -2 it is left alone, -3 the car has it, -4 and -5: see plane_fails */
  u32 opened = 0, pictures = 0;
  (void)unused;
  touch_stack(16);
  for (;;) {
    int late = other && fed > given && GetTickCount() - gave_at < 500;     /* the phone sends nothing while nothing moves: the last picture must not stay inside */
    WaitForSingleObject(work, late ? 10 : 250);
    if (late && seen == asked) collect_other(0);
    if (seen != asked) {
      seen = asked;
      shut();
      closed = seen;
      if (!hold) mark(0);
      config_n = config_all = 0; open = 0; bad = 0; tries = 0;
      lock_in(&lk);
      if (!wanted) { newest = showing = -1; slot_out = slot_in; }
      lock_out(&lk);
      ui_video_bad(0);
    }
    if (open == -2 && !hold) { open = 0; config_n = config_all; ui_video_bad(0); session_video_again(); }
    if (open == -3 && GetTickCount() - opened > 3000) { open = 0; config_n = config_all; session_video_again(); }
    if (open == -4 && GetTickCount() - opened > 2000) { open = 0; config_n = config_all; session_video_again(); }
    if (open > 0 && plane) {
      int s = graph30_state();
      unsigned n = graph30_shown();
      video_pictures += n - plane_seen; plane_seen = n;
      if (s == G30_FAILED || s == G30_HUNG) { open = plane_fails(&tries); opened = GetTickCount(); }
      else if (graph30_wants_key()) { LOG("[video] the phone is asked for a whole picture"); session_video_again(); }
      else if (marked && graph30_idle() && GetTickCount() - opened > 5000) mark(0);
    }
    if (open > 0 && marked && video_pictures - pictures >= 30 && GetTickCount() - opened > 5000) mark(0);
    if (open > 0 && !plane && fed >= 10 && video_pictures == pictures && GetTickCount() - opened > 6000) {
      LOGE("[video] %u pictures went in and none has come out", fed);
      open = -1; ui_video_bad(1); shut(); mark(0); session_smaller();
    }
    while (wanted && seen == asked) {
      u32 i, have;
      lock_in(&lk); have = slot_in - slot_out; i = slot_out % SLOTS; lock_out(&lk);
      if (!have) break;
      /* the slot is ours until slot_out moves on */
      if (!open) {
        lock_in(&lk); now = want; lock_out(&lk);
        if (hold) { open = -2; ui_video_bad(2); }
        else {
          marked = 0; mark(1);
          opened = GetTickCount(); pictures = video_pictures;
          int r = open_decoder(now.w, now.h);
          open = r > 0 ? 1 : r < 0 ? -3 : -1;
          if (open == -3) { ui_video_bad(1); mark(0); }
          if (open > 0) ui_video_bad(0);
          if (open == -1 && video_plane()) open = plane_fails(&tries);
          if (open == -1) { LOGE("[video] there will be no picture in this session"); ui_video_bad(1); shut(); mark(0); session_smaller(); }
        }
      }
      log_sample(slot[i].p, slot[i].n);
      if (slot[i].config) {
        char h[200];
        LOG("[video] the stream's settings, %u bytes, profile %u, level %u: %s", slot[i].n, slot[i].n > 7 ? slot[i].p[5] : 0, slot[i].n > 7 ? slot[i].p[7] : 0, hex_text(h, sizeof h, slot[i].p, slot[i].n, 48));
        if (slot[i].n <= sizeof config) { memcpy(config, slot[i].p, slot[i].n); config_n = config_all = slot[i].n; } else LOGE("[video] settings too large");
      } else if (open > 0) {
        if (fed < 3 || slot[i].n > 200000) { char h[80]; LOGD("[video] picture %u, %u bytes, time %u: %s", fed, slot[i].n, slot[i].ts, hex_text(h, sizeof h, slot[i].p, slot[i].n, 16)); }
        if (give(config, config_n, slot[i].p, slot[i].n, slot[i].ts)) { config_n = 0; bad = 0; } else bad++;
        if (bad > 3 || broken > 20) {
          LOGE("[video] the decoder is started anew");
          shut(); open = 0; bad = 0; config_n = config_all;
          session_video_again();
        }
      }
      lock_in(&lk); if (seen == asked) slot_out++; lock_out(&lk);
      session_video_done(1);
    }
  }
  return 0;
}

/* ---- the thread that takes the pictures ---- */
static void keep_from(const u8 *y, const u8 *uv, u32 row, void *(*copy)(void *, const void *, size_t))
{
  u32 w = (u32)now.cw, h = (u32)now.ch, t = GetTickCount(), need;
  static u32 slow, most, sum, count;
  int to;
  need = w * h * 3 / 2;
  if (picture_room < need) {
    lock_in(&lk);
    newest = showing = -1;
    for (int i = 0; i < 3; i++) picture[i] = ihu_alloc(need);     /* the old ones are left: one may be on its way to the screen */
    picture_room = picture[0] && picture[1] && picture[2] ? need : 0;
    lock_out(&lk);
    if (!picture_room) { LOGE("[video] no memory for pictures"); return; }
  }
  lock_in(&lk);
  for (to = 0; to == newest || to == showing; to++) ;
  lock_out(&lk);
  y += row * (u32)now.y + (u32)now.x; uv += row * (u32)(now.y / 2) + (u32)now.x;
  u8 *o = picture[to];
  for (u32 i = 0; i < h; i++, y += row, o += w) copy(o, y, w);
  for (u32 i = 0; i < h / 2; i++, uv += row, o += w) copy(o, uv, w);
  lock_in(&lk);
  pic_w = (int)w; pic_h = (int)h; newest = to; is_fresh = 1;
  lock_out(&lk);
  video_pictures++;
  t = GetTickCount() - t;
  if (t > most) most = t;
  sum += t;
  if (t > 15) slow++;
  if (++count == 300) { LOGD("[video] taking a picture over: %u ms on average, %u at most, %u of 300 over 15 ms", sum / 300, most, slow); count = sum = most = slow = 0; }
}

static void keep(const omx_buffer *b)
{
  const u32 *p = port[1];
  u32 row = p[14], rows = p[15] ? p[15] : p[13];
  if (!row) row = (u32)((now.w + 31) & ~31);
  if (b->room && row * rows + row * (u32)now.ch / 2 > b->room) { LOGE("[video] a picture smaller than it should be: %u bytes, row %u, rows %u", b->room, row, rows); return; }
  keep_from(b->data + b->offset, b->data + b->offset + row * rows, row, copy_fast);
}

/* the 3.0: takes what is ready. Patient: right after a picture was given, a moment is allowed for it to come out. */
static int collect_other(int patient)
{
  const u8 *y, *uv;
  u32 row;
  for (int i = 0; ; ) {
    int r = vdp_next(&y, &uv, &row);
    if (r < 0) { broken += 21; return 0; }
    if (!r) { if (!patient || given >= fed + 1 || ++i > 2) return 1; Sleep(3); continue; }
    if (!ready_told) { ready_told = 1; LOG("[video] the first picture has come out, brightness of its middle %u", y[row * (u32)(now.h / 2) + (u32)now.w / 2]); }
    broken = 0; given++;
    keep_from(y, uv, row, vdp_copy);
  }
}
static int give_other(const u8 *a, u32 an, const u8 *b, u32 bn)
{
  if (!fed) given = 0;
  gave_at = GetTickCount();
  return vdp_give(a, an, b, bn) && collect_other(1);
}

static DWORD taker(void *unused)
{
  (void)unused;
  touch_stack(8);
  for (;;) {
    WaitForSingleObject(filled_event, 250);
    for (;;) {
      omx_buffer *b = 0;
      int run;
      lock_in(&lk); run = picture_mode; if (out_got != out_put) b = out_full[out_got++ % 64]; taking = b && run; lock_out(&lk);
      if (!b) break;
      if (!run) continue;
      if (b->filled) {
        if (!ready_told) { ready_told = 1; LOG("[video] the first picture has come out: %u bytes, flags %x, brightness of its middle %u", b->filled, b->flags, b->data[b->offset + port[1][14] * (u32)(now.h / 2) + (u32)now.w / 2]); }
        broken = 0;                                    /* it copes */
        keep(b);
      } else LOGD("[video] an empty buffer has come out, flags %x", b->flags);
      b->filled = 0; b->offset = 0; b->flags = 0;
      int e = dec ? dec->fill(dec, b) : -1;
      if (e && picture_mode) LOGE("[video] giving an output buffer back: %x", e);
      taking = 0;
    }
  }
  return 0;
}

const u8 *video_take(const u8 **uv, int *w, int *h, int *fresh)
{
  const u8 *r = 0;
  if (!work) return 0;
  lock_in(&lk);
  if (newest >= 0) { *fresh = is_fresh || showing != newest; is_fresh = 0; showing = newest; r = picture[newest]; *w = pic_w; *h = pic_h; *uv = r + pic_w * pic_h; }
  lock_out(&lk);
  return r;
}

int video_brightest(int from, int to)
{
  int most = -1;
  if (!work) return -1;
  lock_in(&lk);
  if (newest >= 0 && from >= 0 && to <= pic_h) for (int y = from; y < to; y += 6) for (int x = 3; x < pic_w; x += 6) { int l = picture[newest][y * pic_w + x]; if (l > most) most = l; }
  lock_out(&lk);
  return most;
}

static void threads(void)
{
  if (work) return;
  lock_init(&lk);
  room = CreateEventW(0, 0, 0, 0); state_event = CreateEventW(0, 0, 0, 0); filled_event = CreateEventW(0, 0, 0, 0); work = CreateEventW(0, 0, 0, 0);
  thread_start("decoder", decoder, 0, 256 * 1024, 246);
  thread_start("pictures", taker, 0, 128 * 1024, 246);
}

void video_start(int w, int h, int x, int y, int cw, int ch)
{
  if (ending) return;
  threads();
  lock_in(&lk);
  want.w = w; want.h = h; want.x = x; want.y = y; want.cw = cw; want.ch = ch;
  slot_out = slot_in; slots_full = 0; wanted = 1; asked++;
  lock_out(&lk);
  SetEvent(work);
}

void video_stop(void)
{
  if (!work) return;
  lock_in(&lk); wanted = 0; asked++; lock_out(&lk);
  SetEvent(work);
}

/* The app is leaving. The decoder is closed first, and that is waited for: the second processor of an IHU 3.0 keeps a decoder open that the
 * program which opened it has not closed, for the car's own programs to stumble over. */
void video_end(u32 ms)
{
  graph30_end();                                       /* the picture off the unit's video plane first, and the display as it was */
  if (!work) return;
  ending = 1;
  video_stop();
  u32 t = GetTickCount();
  while (closed != asked && GetTickCount() - t < ms) Sleep(10);
  LOG("[video] the app leaves: the decoder %s after %u ms", closed == asked ? "is closed" : "IS STILL OPEN", GetTickCount() - t);
}
