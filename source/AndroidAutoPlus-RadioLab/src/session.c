/* session.c - one connection to a phone: the protocol core (core/aa.c) with the picture, the sound, the car and the screen tied to
 * it. One lock is around the core; what it calls back only takes over what it is given. */
#include "cluster.h"
#include "strip.h"
#include "graph30.h"

static aa *core;
static lock lk, ui_lk;
static ui_state ui;
static int restricted = 0, at_night, on_screen, crop_x, crop_y, used_w, used_h, by_air;
static int part = 10000, part_h, look;                 /* session_part; the lines shown; look: tell the log whether the phone took the new layout */
static u32 stats_at, started_at, part_at;
static int map_ours, map_over;                         /* an IHU 3.0 with the live map: this session's map goes to cluster.c; over: not in this session any more */
static u32 map_quiet;                                  /* since when the phone has stopped it, 0: it has not */
static aa_counts before;

/* ---- what the screen shows ---- */
static void put(char *to, int cap, const char *t) { fmt(to, cap, "%s", t ? t : ""); }

void ui_link(int connected, const char *head, const char *detail)
{
  lock_in(&ui_lk);
  int news = !str_eq(ui.head, head);
  ui.connected = connected;
  put(ui.head, sizeof ui.head, head);
  put(ui.detail, sizeof ui.detail, detail);
  lock_out(&ui_lk);
  if (news) LOG("[ui] %s%s%s", head, detail[0] ? ": " : "", detail);
}

void session_ui(ui_state *u)
{
  lock_in(&ui_lk);
  ui.stock_app = car_stock_app;
  memcpy(u, &ui, sizeof ui);
  lock_out(&ui_lk);
}

void ui_video_bad(int bad) { lock_in(&ui_lk); ui.video_bad = bad; lock_out(&ui_lk); }

static int has(const char *t, const char *what)
{
  for (; *t; t++) { int i = 0; while (what[i] && t[i] == what[i]) i++; if (!what[i]) return 1; }
  return 0;
}

static volatile int silent;                            /* over Wi-Fi: it took the connection and never answered */
int session_silent(void) { return silent; }

static void show_stage(int stage, const char *why)
{
  static const char *const heads[] = { "", "Greeting the phone", "Securing the connection", "Waiting for the phone's consent", "Telling the phone about this screen", "Opening the channels", "Android Auto" };
  char d[260];
  if (stage >= AA_VERSION && stage <= AA_RUNNING) { ui_link(1, heads[stage], stage == AA_VERSION ? "Look at the phone: it may ask for permission." : ""); goto out; }
  if (stage == AA_ENDED) { ui_link(1, "Disconnected", why); goto out; }
  if (stage != AA_FAILED) goto out;
  if (has(why, "alert 4") || has(why, "authenti") || has(why, "certificate"))
    fmt(d, sizeof d, "The phone did not accept the %s. The log has its answer.", session_built_in() ? "app's own certificate" : "certificate from your USB stick");
  else if (by_air && has(why, "no answer to our greeting")) {   /* its server is still busy with a visitor that has gone */
    silent = 1;
    fmt(d, sizeof d, "The phone does not answer. In its Android Auto settings, menu: Stop head unit server, then Start head unit server. Then press Try again.");
  }
  else fmt(d, sizeof d, "%s", why);
  ui_link(1, "It did not work", d);
out:
  if (stage == AA_VERSION) dim_cover(0, 0);            /* the last song belongs to the last session */
  lock_in(&ui_lk);
  ui.stage = stage;
  if (stage != AA_RUNNING) ui.projecting = ui.guiding = ui.playing = ui.lanes[0] = 0;
  if (stage == AA_VERSION) ui.title[0] = ui.artist[0] = ui.album[0] = 0;
  lock_out(&ui_lk);
}

/* ---- called by the core, with its lock held ---- */
static void on_log(void *c, int level, const char *t) { (void)c; log_line(level, "%s", t); }
static u32 on_ms(void *c) { (void)c; return GetTickCount(); }
static void on_wake(void *c) { (void)c; usb_wake(); }
static void on_video(void *c, const u8 *p, u32 n, u32 ts, int config) { (void)c; video_push(p, n, ts, config); }
static volatile int map_wide;                          /* this session's map has the live one's size */
static void on_map(void *c, const u8 *p, u32 n, int config)
{
  (void)c;
  if (!map_ours) map_push(p, n, config);
  else if (map_over) aa_map_done(core, 1);
  else cluster_push(p, n, 0, config);
}
static void on_cover(void *c, const u8 *p, u32 n) { (void)c; dim_cover(p, n); }
static void on_audio(void *c, int stream, const u8 *p, u32 n) { (void)c; sound_data(stream, p, n); }

static int turn_ours, turn_refused, turn_proven;                    /* the next turn on the driver display's map is ours to show; the phone would not have it */
int session_turn_ours(void) { return turn_ours; }

static void on_event(void *c, int e, int a, int b, const char *t)
{
  (void)c;
  switch (e) {
  case AA_EV_STAGE:
    if (a == AA_ENDED || a == AA_FAILED) { video_stop(); map_start(0); cluster_stop(); sound_quiet(); mic_open(0); }
    if (a == AA_RUNNING) turn_proven = 1;              /* what goes wrong after that has another cause */
    if (a == AA_FAILED && turn_ours && !turn_proven) { turn_refused = 1; LOGE("[session] it failed with version 4.3: from now on 1.6 is asked for, and the phone draws the next turn itself"); }
    show_stage(a, t);
    break;
  case AA_EV_PHONE: lock_in(&ui_lk); put(ui.phone, sizeof ui.phone, t); lock_out(&ui_lk); break;
  case AA_EV_VIDEO: LOG("[session] the picture %s", a ? "starts" : "stops"); lock_in(&ui_lk); ui.projecting = a; lock_out(&ui_lk); break;
  case AA_EV_VIDEO_FOCUS:
    LOG("[session] %s", a ? "the phone wants the screen" : "the user leaves Android Auto");
    if (a) aa_video_focus(core, on_screen); else { aa_video_focus(core, 0); lock_in(&ui_lk); ui.projecting = 0; lock_out(&ui_lk); }
    break;
  case AA_EV_MAP:
    LOG("[session] the map %s", a ? "starts" : "stops");
    if (!map_ours) { map_start(a && g_set.map); break; }
    if (map_over) break;
    map_quiet = a ? 0 : GetTickCount() | 1;            /* session_tick ends it: when a whole picture is asked for, it stops and starts at once */
    if (a) cluster_start(AA_MAP_W, AA_MAP_H, (AA_MAP_W - CLUSTER_W) / 2, 0, CLUSTER_W, CLUSTER_H);
    break;
  case AA_EV_AUDIO: sound_stream(a, b); break;
  case AA_EV_AUDIO_FOCUS: sound_focus(a); break;
  case AA_EV_MIC: mic_open(a); break;
  case AA_EV_TURN: lock_in(&ui_lk); put(ui.turn, sizeof ui.turn, t); ui.sign = a; ui.guiding = b; if (!b) ui.distance[0] = ui.lanes[0] = 0; lock_out(&ui_lk); break;
  case AA_EV_DISTANCE: lock_in(&ui_lk); put(ui.distance, sizeof ui.distance, t); lock_out(&ui_lk); break;
  case AA_EV_SONG: lock_in(&ui_lk); if (a == 2) put(ui.album, sizeof ui.album, t); else if (a) put(ui.artist, sizeof ui.artist, t); else put(ui.title, sizeof ui.title, t); lock_out(&ui_lk); break;
  case AA_EV_LANES: lock_in(&ui_lk); put(ui.lanes, sizeof ui.lanes, t); lock_out(&ui_lk); break;
  case AA_EV_PLAYING: lock_in(&ui_lk); ui.playing = a; lock_out(&ui_lk); break;
  }
}

/* ---- the identity: a certificate with its key, which the user brings on a stick (log.c, take_from) ----
 * A phone talks to nobody without one that the authority behind Android Auto has signed, so none is made here and none is in the package. */
static int identity_from(const wchar_t *dirp, const wchar_t *cert, const wchar_t *key)     /* ID_... */
{
  wchar_t a[320], b[320];
  DWORD an = 0, bn = 0;
  wsprintfW(a, L"%s%s", dirp, cert);
  wsprintfW(b, L"%s%s", dirp, key);
  if (!ihu_file_exists(a) || !ihu_file_exists(b)) return ID_MISSING;
  u8 *c = ihu_read_file(a, &an), *k = ihu_read_file(b, &bn);
  int ok = c && k && !aa_identity(core, c, an, k, bn);
  if (c) ihu_free(c);
  if (k) { memset(k, 0, bn); ihu_free(k); }
  return ok ? ID_GOOD : ID_UNUSABLE;
}

static volatile int identity_news = 1, built_in;
void session_identity(void) { identity_news = 1; }
int session_built_in(void) { return built_in; }
int session_ready(void)                                /* only while there is no session, and always on the thread of usb.c */
{
  static int state;
  if (identity_news) {
    identity_news = 0;
    touch_stack(40);
    state = ID_MISSING; built_in = 0;
    if (core) {
      state = identity_from(g_data, L"user-cert.pem", L"user-key.pem");   /* your own, brought on a stick, comes first */
      if (state == ID_MISSING) { state = identity_from(g_app, L"default-cert.pem", L"default-key.pem"); built_in = state == ID_GOOD; }
    }
    LOG("[id] identity: %s", state == ID_GOOD ? (built_in ? "the built-in certificate is in use" : "your own certificate from the stick is in use")
        : state == ID_MISSING ? "none could be loaded, not even the built-in one" : "your certificate from the stick cannot be used, see above (take it off the stick to fall back to the built-in one)");
    lock_in(&ui_lk); ui.identity = state; lock_out(&ui_lk);
  }
  return state == ID_GOOD;
}

void random_bytes(u8 *out, u32 n)
{
  int ok = CeGenRandom(n, out);
  u32 t = GetTickCount();
  for (u32 i = 0; i < n && i < 4; i++) out[i] ^= (u8)(t >> 8 * i);
  if (!ok) LOGE("[id] the unit gives no random numbers, error %u: the connection is not safe from others", GetLastError());
}

/* the compiler does not probe large frames and Windows CE commits a stack page by page: touch them in order */
__attribute__((noinline)) void touch_stack(int pages)
{
  char page[3800];
  page[0] = page[3799] = (char)pages;
  __asm__ volatile("" : : "r"(page) : "memory");       /* or the compiler keeps only the two bytes */
  if (pages > 1) touch_stack(pages - 1);
  __asm__ volatile("" : : "r"(page) : "memory");       /* not a tail call */
}

/* ---- the connection ---- */
#define FINGERS 10
static struct { int used, id, x, y; } finger[FINGERS];

void session_start(void)
{
  static const aa_host host = { 0, on_log, on_event, on_video, on_audio, on_wake, on_ms, on_cover, on_map };
  lock_init(&lk);
  lock_init(&ui_lk);
  core = aa_new(&host, ihu_alloc, ihu_free);
  if (!core) LOGE("[session] no memory");
}

/* An IHU 3.0 is the one without libomxr_core.dll. Its driver display is reached in another way than that of a 3.2: clusterout.c, not plane.c */
int old_unit(void)
{
  static int old = -1;
  if (old < 0) old = !LoadLibraryW(L"libomxr_core.dll");
  return old;
}

/* the picture the phone is asked for, and the part of it that is shown */
static void shape(int *pw, int *ph, int *uw, int *uh)
{
  int h = g_set.resolution, w = h == 480 ? 800 : h == 1080 ? 1920 : 1280, used_w, used_h, plane = video_plane();
  if (plane) w = 1280, h = 720;                        /* an IHU 3.0: the one size, and the part of it, seen on its video plane in a car */
  if (g_set.portrait && h != 480 && !plane) {          /* 480 lines are what is left when nothing else works: always lying */
    w = 720; h = 1280;
    used_w = w;
    used_h = (w * g_set.full_h / g_set.full_w + 2) & ~3;
    if (used_h > h) used_h = h;
  } else {
    used_h = h;
    used_w = plane ? 640 : (h * g_set.full_w / g_set.full_h + 2) & ~3;
    if (used_w > w) used_w = w;
  }
  *pw = w; *ph = h; *uw = used_w; *uh = used_h;
}

int session_dpi_normal(void)
{
  int w, h, uw, uh;
  shape(&w, &h, &uw, &uh);
  return 160 * uw / g_set.full_w;
}

void session_open(int wireless)
{
  static aa_config c;
  int w, h;
  touch_stack(40);
  by_air = wireless; silent = 0;
  shape(&w, &h, &used_w, &used_h);
  memset(&c, 0, sizeof c);
  c.width = w; c.height = h; c.fps = video_plane() ? 30 : g_set.fps;
  c.margin_w = w - used_w; c.margin_h = h - used_h;
  part_h = used_h * part / 10000 & ~1;
  crop_x = c.margin_w / 2; crop_y = c.margin_h / 2;
  c.dpi = g_set.dpi ? g_set.dpi : 160 * used_w * g_set.size / (g_set.full_w * 100);
  c.touch_w = used_w; c.touch_h = used_h;
  c.unacked = wireless && g_set.unacked < 8 ? 8 : g_set.unacked;      /* an answer takes longer through the air */
  c.right_hand_drive = g_set.right_hand_drive; c.mic = 1 /* switched off it is silent, see mic.c */; c.hide_clock = g_set.hide_clock;
  c.protocol = g_set.protocol;
  c.silence = wireless ? 10000 : 5000;                 /* seen on the cable: a phone that takes and gives nothing until it is reset */
  c.map_dpi = g_set.map && g_set.display ? g_set.map_dpi : 0;
  map_wide = g_set.map == MAP_LIVE;
  c.map_w = map_wide ? AA_MAP_LIVE_W : AA_MAP_H;
  map_wide = map_wide && c.map_dpi;
  map_ours = map_wide && old_unit();                   /* a 3.2 has the same map, and shows it with map.c and plane.c */
  c.map_ahead = map_ours ? 2 : map_wide ? 3 : 1;       /* the faster units take one more, and pass over what is late */
  map_over = 0; map_quiet = 0; turn_ours = 0;
  if (map_wide) {                                      /* seen in a car with a 3.0 */
    c.map_beside = 1;
    c.map_dpi = 140;
    c.map_edge_x = 80; c.map_edge_top = c.map_edge_y = 44;     /* the gauges lie over both sides, and the car cuts some rows off above and below: measured on photographs */
    turn_ours = !g_set.map_card && !turn_refused;
    if (turn_ours) { c.map_edge_top = STRIP_Y + STRIP_H + 6; c.protocol = 43; }      /* the lowest that leaves the card out. From 5.0 on other things change as well */
    else if (c.protocol < 6) c.protocol = 6;           /* 1.1 knows nothing of displays; aasdk, which has their fields, asks for 1.6 */
  }
  put(c.bluetooth, sizeof c.bluetooth, g_set.bluetooth);
  put(c.name, sizeof c.name, "Android Auto+");
  put(c.version, sizeof c.version, APP_VERSION);
  random_bytes(c.seed, 32);
  LOG("[session] a new one, %s: %dx%d at %d, of which %dx%d from %d,%d is shown on %dx%d, %d dpi", wireless ? "over Wi-Fi" : "on the cable", w, h, c.fps, used_w, used_h, crop_x, crop_y, g_set.full_w, g_set.full_h, c.dpi);
  LOG("[session] with: driver display %d, its map %d (%s), protocol %d, small layout %d, microphone %d, wireless %d, take over %d, %d pictures ahead, IHU 3.0 %d, OpenMAX %s", g_set.display, g_set.map,
      !c.map_dpi ? "not offered" : map_ours ? "in the car's own way" : map_wide ? "live" : "still", c.protocol, g_set.small_layout, g_set.mic, g_set.wireless, g_set.take_over, c.unacked, ihu30(), old_unit() ? "no" : "yes");
  lock_in(&ui_lk); ui.phone[0] = ui.turn[0] = ui.distance[0] = ui.title[0] = ui.artist[0] = 0; ui.projecting = ui.guiding = ui.playing = ui.sign = 0; lock_out(&ui_lk);
  video_start(w, h, crop_x, crop_y, used_w, used_h);
  lock_in(&lk);
  started_at = stats_at = GetTickCount();
  memset(&before, 0, sizeof before);
  memset(finger, 0, sizeof finger);                    /* one that was down when the last session broke off never came up */
  aa_start(core, &c);
  aa_driving(core, restricted ? AA_DRIVE_RESTRICTED : AA_DRIVE_FREE);
  aa_night(core, at_night);
  aa_video_focus(core, on_screen);
  if (g_set.small_layout) aa_layout(core, used_h - part_h);
  part_at = started_at; look = part_h < used_h ? 2 : 0;
  lock_out(&lk);
}

void session_feed(const u8 *p, u32 n) { lock_in(&lk); aa_feed(core, p, n); lock_out(&lk); }
int session_out(u8 *p, int cap) { lock_in(&lk); int n = aa_next_out(core, p, cap); lock_out(&lk); return n; }
void session_drop(const char *why) { lock_in(&lk); aa_drop(core, why); lock_out(&lk); }
void session_bye(void) { cluster_stop(); lock_in(&lk); aa_bye(core); lock_out(&lk); }
int session_crossed(void) { aa_counts c; if (!core) return 0; lock_in(&lk); aa_get_counts(core, &c); lock_out(&lk); return c.foreign != 0; }
int session_stage(void) { return core ? aa_stage_of(core) : AA_IDLE; }
void session_video_done(int frames) { lock_in(&lk); aa_video_done(core, frames); lock_out(&lk); }
int session_map_wide(void) { return map_wide; }
void session_map_done(int frames) { lock_in(&lk); aa_map_done(core, frames); lock_out(&lk); }
void session_map(int on)
{
  if (!core) return;
  lock_in(&lk);
  if (!map_ours) { aa_map(core, on); map_start(on); }  /* the one on an IHU 3.0: session_tick */
  lock_out(&lk);
}
void session_map_again(void) { lock_in(&lk); if (!map_over) aa_map_again(core); lock_out(&lk); }
void session_map_over(void) { lock_in(&lk); map_over = 1; aa_map(core, 0); lock_out(&lk); }
void session_audio_focus(int state, int by_itself) { if (state == AA_FOCUS_GAIN) dim_again(); lock_in(&lk); aa_audio_focus(core, state, by_itself); lock_out(&lk); }
void session_mic(const short *pcm, int samples) { lock_in(&lk); aa_mic(core, pcm, samples); lock_out(&lk); }
void session_driving(int r) { restricted = r; if (!core) return; lock_in(&lk); aa_driving(core, r ? AA_DRIVE_RESTRICTED : AA_DRIVE_FREE); lock_out(&lk); }
void session_night(int n) { at_night = n; if (!core) return; lock_in(&lk); aa_night(core, n); lock_out(&lk); }
void session_key(int code) { lock_in(&lk); aa_key(core, code, 1); aa_key(core, code, 0); lock_out(&lk); }
int session_voice(void) { if (!core) return 0; lock_in(&lk); int r = aa_voice(core); lock_out(&lk); return r; }
void session_screen(int ours)
{
  if (ours == on_screen) return;
  on_screen = ours;
  lock_in(&lk); aa_video_focus(core, ours); lock_out(&lk);
}

void session_part(int p)
{
  if (p == part) return;
  lock_in(&lk);
  part = p; part_h = used_h * p / 10000 & ~1;
  if (g_set.small_layout) aa_layout(core, used_h - part_h);
  part_at = GetTickCount(); look = part_h < used_h ? 2 : 0;
  lock_out(&lk);
}

void session_video_again(void)                         /* a decoder that starts anew needs a whole picture: the phone sends one when it gets the screen */
{
  lock_in(&lk);
  if (on_screen) { aa_video_focus(core, 0); aa_video_focus(core, 1); }
  lock_out(&lk);
}

void session_smaller(void)
{
  if (g_set.resolution == 480) return;
  if (g_set.portrait) {
    LOGE("[session] no upright picture: a lying one from now on, and the phone is asked once more");
    g_set.portrait = 0;
    settings_save();
    usb_retry();
    return;
  }
  LOGE("[session] no picture at %d lines: 480 from now on, and the phone is asked once more", g_set.resolution);
  g_set.resolution = 480;
  settings_save();
  usb_retry();
}

void session_show(void)                                /* back, after the user has left Android Auto in the phone's menu */
{
  LOG("[session] back to Android Auto");
  lock_in(&lk); aa_video_focus(core, 1); lock_out(&lk);
}

void session_tick(void)
{
  u32 now = GetTickCount();
  lock_in(&lk);
  aa_tick(core);
  if (look && now - part_at >= (look == 2 ? 1500 : 5000) && aa_stage_of(core) == AA_RUNNING) {      /* laid out anew, the phone leaves the hidden part black */
    int l = video_brightest(part_h + 12, used_h);
    if (l >= 0) { look--; LOG("[session] small view, %d of %d lines: the phone %s (brightest point below: %d)", part_h, used_h, l < 24 ? "has laid itself out for it" : "still draws below it", l); }
  }
  if (map_ours && !map_over && (g_set.map != MAP_LIVE || !g_set.display)) { LOG("[session] the driver display's map is switched off"); map_over = 1; cluster_stop(); aa_map(core, 0); }
  if (map_quiet && (int)(now - map_quiet) >= 1000) { map_quiet = 0; cluster_stop(); }
  if (now - stats_at >= 5000 && aa_stage_of(core) >= AA_TLS) {
    static unsigned decoded, drawn;
    aa_counts c;
    aa_get_counts(core, &c);
    LOGD("[stats] %u s: in %u kB, out %u kB, frames %u; pictures: %u came (%u kB), %u decoded, %u drawn; sound %u/%u/%u kB, mic %u kB; touches %u; ping %u ms; waiting to go out %u",
         (now - started_at) / 1000, (c.in_bytes - before.in_bytes) >> 10, (c.out_bytes - before.out_bytes) >> 10, c.in_frames - before.in_frames, c.video_frames - before.video_frames,
         (c.video_bytes - before.video_bytes) >> 10, video_pictures - decoded, screen_drawn - drawn, (c.audio_bytes[0] - before.audio_bytes[0]) >> 10, (c.audio_bytes[1] - before.audio_bytes[1]) >> 10,
         (c.audio_bytes[2] - before.audio_bytes[2]) >> 10, (c.mic_bytes - before.mic_bytes) >> 10, c.touches, c.ping_ms, c.queued);
    before = c; decoded = video_pictures; drawn = screen_drawn; stats_at = now;
  }
  lock_out(&lk);
}

/* ---- fingers ---- */
void session_touch(int kind, int id, int x, int y)
{
  aa_point p[FINGERS];
  int n = 0, at = -1, index = 0, others = 0;
  if (session_stage() != AA_RUNNING) return;
  lock_in(&lk);
  for (int i = 0; i < FINGERS; i++) if (finger[i].used && finger[i].id == id) at = i;
  if (kind == 0 && at < 0) for (int i = 0; i < FINGERS && at < 0; i++) if (!finger[i].used) { at = i; finger[i].used = 1; finger[i].id = id; }
  if (kind != 3 && at < 0) { lock_out(&lk); return; }
  if (kind != 3) { finger[at].x = x * used_w / 10000; finger[at].y = y * part_h / 10000; }
  if (kind == 2) { lock_out(&lk); return; }            /* told with 3, all of them at once */
  for (int i = 0; i < FINGERS; i++) if (finger[i].used) {
    if (i == at) index = n; else others++;
    p[n].id = i; p[n].x = finger[i].x; p[n].y = finger[i].y; n++;
  }
  if (n) aa_touch(core, kind == 3 ? AA_MOVE : kind == 0 ? (others ? AA_DOWN_MORE : AA_DOWN) : others ? AA_UP_ONE : AA_UP, kind == 3 ? 0 : index, p, n);
  if (kind == 1) finger[at].used = 0;
  lock_out(&lk);
}
