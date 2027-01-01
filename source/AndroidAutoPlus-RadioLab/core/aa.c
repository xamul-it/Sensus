/* aa.c - see aa.h.
 *
 * A frame: channel, flags, length (2 bytes), for the first of several the whole message's length (4 bytes), then the data,
 * encrypted once TLS is up. A message: its number (2 bytes), then a protobuf, or for sound and pictures a time and the data.
 * The numbers of the fields are those that Volvo's own Android Auto on the unit writes (read out of its serialisers). What is said
 * when, and the newer messages, follow OpenAuto Prodigy (libs/prodigy-oaa-protocol), aasdk and Hyundai-Gen15-AA-Mod. */
#include "aa.h"
#include "tls.h"

enum { F_FIRST = 1, F_LAST = 2, F_CONTROL = 4, F_CRYPT = 8 };
enum { CH_CONTROL, CH_VIDEO, CH_INPUT, CH_SENSOR, CH_MEDIA, CH_GUIDANCE, CH_SPEECH, CH_MIC, CH_BLUETOOTH, CH_NAVIGATION, CH_PLAYBACK, CH_MAP, CH_MAP_INPUT, CHANNELS };
static const char *const channel_name[CHANNELS] = { "control", "video", "input", "sensors", "media sound", "guidance sound", "speech sound", "microphone", "bluetooth", "navigation", "playback", "map", "map input" };
static int streams(int ch) { return ch == CH_VIDEO || ch == CH_MAP || (ch >= CH_MEDIA && ch <= CH_MIC); }

/* channel 0, and any channel when the frame says "control" */
enum { M_VERSION = 1, M_VERSION_ANSWER, M_TLS, M_AUTH, M_DISCOVER, M_SERVICES, M_OPEN, M_OPENED, M_CLOSE, M_PING = 11, M_PONG, M_NAV_ASK, M_NAV_FOCUS,
       M_BYE, M_BYE_ANSWER, M_VOICE, M_AUDIO_ASK, M_AUDIO_FOCUS };
/* sound, pictures, microphone */
enum { S_DATA = 0, S_CONFIG_DATA = 1, S_SETUP = 0x8000, S_START, S_STOP, S_CONFIG, S_ACK, S_MIC_ASK, S_MIC_ANSWER, S_VIDEO_ASK, S_VIDEO_FOCUS, S_LAYOUT, S_LAYOUT_PHONE, S_THEME = 0x8011, S_THEME_ANSWER };
enum { I_REPORT = 0x8001, I_BIND, I_BOUND };
enum { X_ASK = 0x8001, X_ANSWER, X_BATCH };            /* sensors */
enum { SENSOR_NIGHT = 10, SENSOR_DRIVING = 13 };

static const char *message_name(int ch, int control, int id)
{
  static const char *const c[] = { "?", "version", "version answer", "TLS", "authentication", "service discovery", "services", "open channel", "channel opened", "close channel",
    "?", "ping", "ping answer", "navigation focus wanted", "navigation focus", "goodbye", "goodbye answer", "voice session", "sound focus wanted", "sound focus",
    "car devices wanted", "car devices", "user switch", "battery", "calls possible", "user switch answer", "services update" };
  static const char *const m[] = { "setup", "start", "stop", "config", "ack", "microphone wanted", "microphone answer", "screen wanted", "screen focus", "layout", "the phone's layout" };
  if (ch == CH_CONTROL || control) return id < (int)(sizeof c / sizeof *c) ? c[id] : id == 0xFF ? "UNEXPECTED MESSAGE" : id == 0xFFFF ? "FRAMING ERROR" : "?";
  if (streams(ch)) return id == 0 ? "data" : id == 1 ? "codec settings" : id >= 0x8000 && id < 0x800B ? m[id - 0x8000] : id == S_THEME ? "theme" : id == S_THEME_ANSWER ? "theme answer" : "?";
  if (ch == CH_INPUT || ch == CH_MAP_INPUT) return id == I_REPORT ? "input" : id == I_BIND ? "keys wanted" : id == I_BOUND ? "keys" : "?";
  if (ch == CH_SENSOR) return id == X_ASK ? "sensor wanted" : id == X_ANSWER ? "sensor answer" : id == X_BATCH ? "sensor values" : "?";
  return "";
}

typedef struct message { struct message *next; u8 ch, flags; u32 n, at; u8 data[4]; } message;
typedef struct { u8 *b; u32 n, cap, total; int open, busy; } channel;

struct aa {
  aa_host host;
  void *(*alloc)(size_t);
  void (*release)(void *);
  aa_config conf;
  identity id;
  tls tls;
  int stage, tls_on, plain_done, greeted_again, talking, voice_try;
  u32 voice_at;
  /* coming in */
  u8 frame[8 + 65536];
  u32 have;
  channel ch[CHANNELS];
  int cur;                                             /* the channel of the frame being decrypted */
  /* going out: a queue in one ring of memory */
  u8 *ring;
  u32 ring_at, ring_from;
  message *first, *last;
  u8 plain[AA_FRAME_OUT];
  /* the channels */
  int session[CHANNELS];
  int map_on, map_set, map_told;                       /* wanted; the phone has set it up; what it was told: 1 the map is seen, 0 it is not */
  int below, below_told, layout_trouble;               /* aa_layout */
  u32 layout_at;
  char lanes[64];                                      /* as last told */
  int video_focus, video_started, mic_open, mic_unacked, mic_window, mic_acked;
  int driving, night, want_driving, want_night;
  int focus_wanted; u32 focus_at;
  /* time */
  u32 started, heard, pinged, stage_at, summed, mic_at;
  int ping_open;
  aa_counts n, before;
  u32 told[CHANNELS];
  struct { u16 id; u8 ch, out, control; u32 at, n; } kind[56];      /* when each kind of message last came or went, for the log at the end */
  int kinds;
};
#define RING (512 * 1024u)

/* ---- the log ---- */
static void say(aa *s, int level, const char *f, ...)
{
  char line[900];
  va_list ap;
  va_start(ap, f);
  fmt_v(line, sizeof line, f, ap);
  va_end(ap);
  s->host.log(s->host.ctx, level, line);
}
static void tls_log(void *ctx, const char *text) { say(ctx, AA_INFO, "[tls] %s", text); }

/* the last of every kind of message, newest first: what a connection was doing when it broke */
static void note(aa *s, int out, int ch, int control, int id)
{
  int i = 0;
  while (i < s->kinds && !(s->kind[i].id == id && s->kind[i].ch == ch && s->kind[i].out == out && s->kind[i].control == control)) i++;
  if (i == s->kinds) {
    if (i == (int)(sizeof s->kind / sizeof *s->kind)) return;
    s->kinds++;
    s->kind[i].id = (u16)id; s->kind[i].ch = (u8)ch; s->kind[i].out = (u8)out; s->kind[i].control = (u8)control; s->kind[i].n = 0;
  }
  s->kind[i].at = s->host.ms(s->host.ctx); s->kind[i].n++;
}
static void tell_kinds(aa *s, u32 now)
{
  char t[800];
  int o = 0, k = 0;
  say(s, AA_DETAIL, "[aa] at the end: the last word from the phone %u ms ago, the last ping %u ms ago and %s, %u messages waiting to go out", now - s->heard, now - s->pinged, s->ping_open ? "not answered" : "answered", s->n.queued);
  for (; k < s->kinds; k++) {
    int b = -1;
    for (int i = 0; i < s->kinds; i++) if (s->kind[i].n && (b < 0 || now - s->kind[i].at < now - s->kind[b].at)) b = i;
    if (b < 0) break;
    o += fmt(t + o, (int)sizeof t - o, "%s%s %s %s, %u ms ago, %u in all", o ? "; " : "", s->kind[b].out ? ">" : "<", channel_name[s->kind[b].ch], message_name(s->kind[b].ch, s->kind[b].control, s->kind[b].id), now - s->kind[b].at, s->kind[b].n);
    s->kind[b].n = 0;
    if (o > 600) { say(s, AA_DETAIL, "[aa] %s", t); o = 0; }
  }
  if (o) say(s, AA_DETAIL, "[aa] %s", t);
  s->kinds = 0;
}

static const char *const stage_name[] = { "idle", "greeting the phone", "TLS handshake", "authentication", "waiting for the phone's questions", "opening channels", "running", "ended", "failed" };
static void set_stage(aa *s, int stage, const char *why)
{
  if (s->stage == stage) return;
  u32 now = s->host.ms(s->host.ctx);
  say(s, stage == AA_FAILED ? AA_ERROR : AA_INFO, "[aa] stage: %s -> %s after %u ms%s%s", stage_name[s->stage], stage_name[stage], now - s->stage_at, why ? ": " : "", why ? why : "");
  if (stage >= AA_ENDED && s->stage == AA_RUNNING) tell_kinds(s, now);
  if (stage >= AA_ENDED && s->layout_at) {             /* twice an end right after it: this phone does not bear it */
    if (now - s->layout_at < 3000 && s->layout_trouble < 2 && ++s->layout_trouble == 2) say(s, AA_ERROR, "[aa] the phone went twice after a new layout: it is not sent one again");
    s->layout_at = 0;
  }
  s->stage = stage; s->stage_at = now;
  if (stage == AA_ENDED || stage == AA_FAILED) { s->first = s->last = 0; }
  s->host.event(s->host.ctx, AA_EV_STAGE, stage, 0, why ? why : "");
}
static int live(const aa *s) { return s->stage >= AA_VERSION && s->stage <= AA_RUNNING; }
static void event(aa *s, int e, int a, int b, const char *text) { s->host.event(s->host.ctx, e, a, b, text ? text : ""); }

/* ---- going out ---- */
/* messages lie one behind the other in the ring and leave in the same order; a gap at its end is skipped */
static message *room_for(aa *s, u32 n)
{
  u32 need = (u32)((sizeof(message) + n + 7) & ~7u);
  if (!s->first) s->ring_at = s->ring_from = 0;
  if (!s->first || s->ring_at > s->ring_from) {
    if (RING - s->ring_at >= need) goto fits;
    if (s->first && s->ring_from > need) { s->ring_at = 0; goto fits; }
    return 0;
  }
  if (s->ring_from - s->ring_at <= need) return 0;
fits:;
  message *m = (message *)(void *)(s->ring + s->ring_at);
  s->ring_at += need;
  return m;
}

static void post(aa *s, int ch, int flags, int id, const u8 *p, int n)
{
  static const u8 none[1];
  if (!live(s)) return;
  if (n < 0) { say(s, AA_ERROR, "[aa] a message of ours did not fit: %s, %s", channel_name[ch], message_name(ch, flags & F_CONTROL, id)); return; }
  message *m = room_for(s, (u32)n + 2);
  if (!m) { say(s, AA_ERROR, "[aa] the phone takes nothing any more, dropped: %s, %s", channel_name[ch], message_name(ch, flags & F_CONTROL, id)); return; }
  m->next = 0; m->ch = (u8)ch; m->flags = (u8)flags; m->n = (u32)n + 2; m->at = 0;
  m->data[0] = (u8)(id >> 8); m->data[1] = (u8)id;
  memcpy(m->data + 2, n ? p : none, (size_t)n);
  if (s->last) s->last->next = m; else s->first = m;
  s->last = m;
  s->n.queued++;
  note(s, 1, ch, (flags & F_CONTROL) != 0, id);
  int often = id == I_REPORT || id == S_ACK || id == M_PING || id == M_PONG || (ch == CH_MIC && id == S_DATA);
  if (!often) {
    char t[700];
    if (ch == CH_CONTROL && (id == M_TLS || id == M_VERSION)) say(s, AA_DETAIL, "[aa] > %s, %d bytes", message_name(ch, 1, id), n);
    else { pb_text(t, sizeof t, p, (u32)n); say(s, AA_DETAIL, "[aa] > %s: %s (%x) %s", channel_name[ch], message_name(ch, flags & F_CONTROL, id), id, t); }
  }
  s->host.wake(s->host.ctx);
}
static void send_pb(aa *s, int ch, int id, const pbw *w) { post(s, ch, F_CRYPT, id, w->b, w->n); }
static void send_tls(void *ctx, const u8 *p, u32 n) { post(ctx, CH_CONTROL, 0, M_TLS, p, (int)n); }
static void send_int(aa *s, int ch, int flags, int id, int field, int v)
{
  u8 b[16]; pbw w;
  pb_init(&w, b, sizeof b);
  pb_int(&w, field, v);
  post(s, ch, flags, id, w.b, w.n);
}

#define PLAIN_MOST 0x3C00
int aa_next_out(aa *s, u8 *out, int cap)
{
  message *m = s->first;
  if (!m || cap < AA_FRAME_OUT) return 0;
  u32 left = m->n - m->at, n = left > PLAIN_MOST ? PLAIN_MOST : left;
  int flags = (m->flags & (F_CONTROL | F_CRYPT)) | (m->at ? 0 : F_FIRST) | (n == left ? F_LAST : 0), h = 4;
  if ((flags & (F_FIRST | F_LAST)) == F_FIRST) { out[4] = (u8)(m->n >> 24); out[5] = (u8)(m->n >> 16); out[6] = (u8)(m->n >> 8); out[7] = (u8)m->n; h = 8; }
  int len = (int)n;
  if (flags & F_CRYPT) {
    len = tls_encrypt(&s->tls, m->data + m->at, n, out + h, (u32)(cap - h));
    if (len < 0) {
      char e[200];
      set_stage(s, AA_FAILED, tls_error(&s->tls, e, sizeof e));
      return 0;
    }
  } else memcpy(out + h, m->data + m->at, n);
  out[0] = m->ch; out[1] = (u8)flags; out[2] = (u8)(len >> 8); out[3] = (u8)len;
  m->at += n;
  if (m->at == m->n) {
    s->first = m->next;
    if (!s->first) s->last = 0;
    s->ring_from = s->first ? (u32)((u8 *)s->first - s->ring) : s->ring_at;
    s->n.queued--;
  }
  s->n.out_bytes += (u32)(h + len);
  return h + len;
}

/* ---- what we are, for the phone ---- */
static void add_service(pbw *all, int id, int field, const pbw *what)
{
  u8 b[600]; pbw w;
  pb_init(&w, b, sizeof b);
  pb_int(&w, 1, id);
  pb_sub(&w, field, what);
  pb_sub(all, 1, &w);
}
static void audio_format(pbw *w, int field, int rate, int channels)
{
  u8 b[24]; pbw a;
  pb_init(&a, b, sizeof b);
  pb_int(&a, 1, rate); pb_int(&a, 2, 16); pb_int(&a, 3, channels);
  pb_sub(w, field, &a);
}

/* What of a picture is not to be used, in the newer way. A phone that finds this no longer looks at the two margins beside it, so they are in it again. */
static void more_of_it(pbw *v, int margin_w, int margin_h, int edge_x, int edge_top, int edge_y, int ours)     /* ours: what the phone leaves out as we show it. 1 the clock, 5 the next turn */
{
  u8 a[80], b[24]; pbw all, side;
  pb_init(&all, a, sizeof a);
  for (int i = 1; i <= (edge_x || edge_top || edge_y ? 3 : 1); i++) {      /* 1: nothing is drawn there; 2 and 3: drawn, but nothing that has to be read */
    int x = i == 1 ? margin_w / 2 : edge_x, top = i == 1 ? margin_h / 2 : edge_top;
    pb_init(&side, b, sizeof b);
    pb_int(&side, 1, top); pb_int(&side, 2, i == 1 ? margin_h - top : edge_y); pb_int(&side, 3, x); pb_int(&side, 4, i == 1 ? margin_w - x : x);
    pb_sub(&all, i, &side);
  }
  pb_int(&all, 5, ours);
  pb_sub(v, 11, &all);
}

static void send_services(aa *s)
{
  static u8 all_b[2048];
  u8 b[600], b2[200]; pbw all, w, v;
  const aa_config *c = &s->conf;
  pb_init(&all, all_b, sizeof all_b);

  /* pictures */
  pb_init(&v, b2, sizeof b2);
  pb_int(&v, 1, c->width == 720 ? 6 : c->width == 1920 ? 3 : c->width == 1280 ? 2 : 1);     /* 6: 720x1280, upright */
  pb_int(&v, 2, c->fps == 60 ? 1 : 2);
  pb_int(&v, 3, c->margin_w);
  pb_int(&v, 4, c->margin_h);
  pb_int(&v, 5, c->dpi);
  pb_int(&v, 7, 800);                                  /* mm from the eyes to the screen, as the stock app says */
  pb_int(&v, 9, c->dpi);
  pb_int(&v, 10, 3);                                   /* H.264, for phones that look here */
  if (c->protocol >= 43 && c->hide_clock) more_of_it(&v, c->margin_w, c->margin_h, 0, 0, 0, 1);     /* from 4.3 on the clock is left out for this, and no longer for field 13 below */
  pb_init(&w, b, sizeof b);
  pb_int(&w, 1, 3);                                    /* H.264 */
  pb_sub(&w, 4, &v);
  pb_int(&w, 5, 1);                                    /* also during a call */
  if (c->map_dpi && c->map_beside) { pb_int(&w, 6, 0); pb_int(&w, 7, 0); }      /* screen 0, the main one */
  add_service(&all, CH_VIDEO, 3, &w);

  /* the map for the driver display: a second screen, of the kind "cluster", as LIVI offers it; with keys of its own, of which there are none */
  if (c->map_dpi) {
    int side = (AA_MAP_W - c->map_w) / 2;
    pb_init(&v, b2, sizeof b2);
    pb_int(&v, 1, 1); pb_int(&v, 2, 2);                /* 800x480, 30 */
    pb_int(&v, 3, 2 * side); pb_int(&v, 4, 0);
    pb_int(&v, 5, c->map_dpi);
    if (c->map_beside) { pb_int(&v, 7, 800); pb_int(&v, 9, c->map_dpi); } else pb_int(&v, 8, 10000);
    pb_int(&v, 10, 3);
    more_of_it(&v, 2 * side, 0, c->map_edge_x, c->map_edge_top, c->map_edge_y, 5);      /* the turns are shown by us: the phone need not draw them on it */
    pb_init(&w, b, sizeof b);
    pb_int(&w, 1, 3);
    pb_sub(&w, 4, &v);
    if (c->map_beside) pb_int(&w, 5, 1);               /* also during a call */
    pb_int(&w, 6, 1); pb_int(&w, 7, 1);                /* screen 1; a cluster */
    add_service(&all, CH_MAP, 3, &w);
    pb_init(&w, b, sizeof b);
    pb_int(&w, 5, 1);
    add_service(&all, CH_MAP_INPUT, 4, &w);
  }

  /* touches and keys */
  static const int keys[] = { AA_KEY_HOME, AA_KEY_BACK, AA_KEY_CALL_END, AA_KEY_SEARCH, AA_KEY_PLAY_PAUSE, AA_KEY_NEXT, AA_KEY_PREVIOUS, AA_KEY_PLAY, AA_KEY_PAUSE, AA_KEY_ASSIST };
  pb_init(&v, b2, sizeof b2);
  pb_int(&v, 1, c->touch_w); pb_int(&v, 2, c->touch_h); pb_int(&v, 3, 1);
  pb_init(&w, b, sizeof b);
  pb_packed(&w, 1, keys, sizeof keys / sizeof *keys);
  pb_sub(&w, 2, &v);
  add_service(&all, CH_INPUT, 4, &w);

  /* sensors */
  pb_init(&w, b, sizeof b);
  static const int sensors[] = { SENSOR_DRIVING, SENSOR_NIGHT };
  for (int i = 0; i < 2; i++) { pb_init(&v, b2, sizeof b2); pb_int(&v, 1, sensors[i]); pb_sub(&w, 1, &v); }
  add_service(&all, CH_SENSOR, 2, &w);

  /* the three sounds */
  static const struct { int ch, type, rate, channels; } sounds[] = { { CH_MEDIA, 3, 48000, 2 }, { CH_GUIDANCE, 1, 16000, 1 }, { CH_SPEECH, 2, 16000, 1 } };
  for (int i = 0; i < 3; i++) {
    pb_init(&w, b, sizeof b);
    pb_int(&w, 1, 1); pb_int(&w, 2, sounds[i].type);
    audio_format(&w, 3, sounds[i].rate, sounds[i].channels);
    pb_int(&w, 5, 1);
    add_service(&all, sounds[i].ch, 3, &w);
  }
  if (c->mic) {
    pb_init(&w, b, sizeof b);
    pb_int(&w, 1, 1);
    audio_format(&w, 2, 16000, 1);
    pb_int(&w, 3, 1);
    add_service(&all, CH_MIC, 5, &w);
  }
  if (c->bluetooth[0]) {
    static const int ways[] = { 4, 3 };                /* numeric comparison, PIN */
    pb_init(&w, b, sizeof b);
    pb_str(&w, 1, c->bluetooth);
    pb_packed(&w, 2, ways, 2);
    add_service(&all, CH_BLUETOOTH, 6, &w);
  }
  pb_init(&w, b, sizeof b);
  pb_int(&w, 1, 1000); pb_int(&w, 2, 2);               /* turns as numbers, not as pictures */
  add_service(&all, CH_NAVIGATION, 8, &w);
  pb_init(&w, b, sizeof b);
  add_service(&all, CH_PLAYBACK, 9, &w);

  pb_str(&all, 2, "Volvo"); pb_str(&all, 3, "Sensus"); pb_str(&all, 4, "2017"); pb_str(&all, 5, "aaprodigy");
  pb_int(&all, 6, c->right_hand_drive ? 1 : 0);
  pb_str(&all, 7, "Volvo"); pb_str(&all, 8, c->name); pb_str(&all, 9, c->version); pb_str(&all, 10, c->version);
  pb_int(&all, 11, 0);
  if (c->hide_clock) pb_int(&all, 13, 1);
  pb_str(&all, 14, c->name);
  pb_int(&all, 15, 0);
  send_pb(s, CH_CONTROL, M_SERVICES, &all);
}

/* ---- sensors ---- */
static void send_sensor(aa *s, int type, int value)
{
  u8 b[32], b2[16]; pbw w, v;
  if (!s->ch[CH_SENSOR].open) return;
  pb_init(&v, b2, sizeof b2); pb_int(&v, 1, value);
  pb_init(&w, b, sizeof b); pb_sub(&w, type, &v);      /* the field of a batch has the sensor's own number */
  send_pb(s, CH_SENSOR, X_BATCH, &w);
}
void aa_driving(aa *s, int bits) { if (s->driving == bits) return; s->driving = bits; say(s, AA_INFO, "[aa] driving restriction %d", bits); if (s->want_driving) send_sensor(s, SENSOR_DRIVING, bits); }
void aa_night(aa *s, int night) { if (s->night == night) return; s->night = night; if (s->want_night) send_sensor(s, SENSOR_NIGHT, night); }

/* ---- messages ---- */
static void on_control(aa *s, int ch, int id, const u8 *p, u32 n)
{
  u8 b[64]; pbw w;
  pbr r;
  char t[260];
  pb_init(&w, b, sizeof b);
  switch (id) {
  case M_VERSION_ANSWER: {
    int major = n >= 2 ? p[0] << 8 | p[1] : -1, minor = n >= 4 ? p[2] << 8 | p[3] : -1, status = n >= 6 ? p[4] << 8 | p[5] : 0;
    say(s, AA_INFO, "[aa] the phone speaks version %d.%d, status %x", major, minor, status);
    if (s->stage != AA_VERSION) return;
    if (status) { fmt(t, sizeof t, "the phone refuses our version (status %x)", status); set_stage(s, AA_FAILED, t); return; }
    if (!s->id.key_type) say(s, AA_ERROR, "[aa] we have no certificate to show");
    set_stage(s, AA_TLS, 0);
    tls_start(&s->tls, &s->id, s->conf.seed, tls_log, s);
    if (tls_push(&s->tls, 0, 0, send_tls, send_tls) < 0) set_stage(s, AA_FAILED, tls_error(&s->tls, t, sizeof t));
    return;
  }
  case M_TLS:
    if (s->stage != AA_TLS) { say(s, AA_ERROR, "[aa] TLS data at the wrong time"); return; }
    if (tls_push(&s->tls, p, n, send_tls, send_tls) < 0) { set_stage(s, AA_FAILED, tls_error(&s->tls, t, sizeof t)); return; }
    if (!tls_ready(&s->tls)) return;
    say(s, AA_INFO, "[tls] encrypted: %s; our certificate was %s", tls_cipher(&s->tls, t, sizeof t), s->tls.asked ? "asked for" : "NOT asked for");
    pb_int(&w, 1, 0);
    set_stage(s, AA_AUTH, 0);
    post(s, CH_CONTROL, 0, M_AUTH, w.b, w.n);
    s->tls_on = 1;
    return;
  case M_AUTH: {
    int status = (int)pb_get(p, n, 1, 0);
    if (status) { fmt(t, sizeof t, "the phone refuses us, status %d%s", status, status < 0 ? " (it does not accept our certificate, or not our values)" : ""); set_stage(s, AA_FAILED, t); }
    return;
  }
  case M_DISCOVER:
    pb_read(&r, p, n);
    t[0] = 0;
    while (pb_next(&r)) if ((r.field == 4 || r.field == 5) && r.type == 2) {
      int l = (int)strlen(t), k = 0;
      if (l) t[l++] = ' ';
      for (; k < (int)r.len && l < 120; k++) t[l++] = (char)r.data[k];
      t[l] = 0;
    }
    say(s, AA_INFO, "[aa] accepted: the phone asks what we have");       /* its name stays out of the log */
    event(s, AA_EV_PHONE, 0, 0, t);
    set_stage(s, AA_DISCOVERY, 0);
    send_services(s);
    set_stage(s, AA_CHANNELS, 0);
    return;
  case M_OPEN: {
    int service = (int)pb_get(p, n, 2, 0), known = ch > 0 && ch < CHANNELS;
    if (service != ch) say(s, AA_ERROR, "[aa] channel %d opened for service %d", ch, service);
    if (known) { s->ch[ch].open = 1; say(s, AA_INFO, "[aa] channel open: %s", channel_name[ch]); }
    if (known) send_int(s, ch, F_CONTROL | F_CRYPT, M_OPENED, 1, 0);
    return;
  }
  case M_CLOSE: if (ch > 0 && ch < CHANNELS) { s->ch[ch].open = 0; say(s, AA_INFO, "[aa] channel closed: %s", channel_name[ch]); } return;
  case M_PING: pb_u64(&w, 1, pb_get(p, n, 1, 0)); post(s, CH_CONTROL, 0, M_PONG, w.b, w.n); return;     /* pings go in the clear */
  case M_PONG: s->ping_open = 0; s->n.ping_ms = s->host.ms(s->host.ctx) - s->pinged; return;
  case M_NAV_ASK: pb_int(&w, 1, 2); send_pb(s, CH_CONTROL, M_NAV_FOCUS, &w); return;       /* the phone may guide */
  case M_BYE:
    say(s, AA_INFO, "[aa] the phone says goodbye, reason %d", (int)pb_get(p, n, 1, 0));
    send_pb(s, CH_CONTROL, M_BYE_ANSWER, &w);
    s->plain_done = 1;                                 /* aa_tick ends it once the answer has left */
    return;
  case M_BYE_ANSWER: set_stage(s, AA_ENDED, "goodbye said"); return;
  case M_VOICE: s->talking = pb_get(p, n, 1, 0) == 1; if (s->talking && s->voice_try) { say(s, AA_INFO, "[aa] the phone listens, after way %d of asking", s->voice_try); s->voice_try = 0; } say(s, AA_INFO, "[aa] voice session %s", s->talking ? "starts" : "ends"); return;
  case M_AUDIO_ASK: {
    static const char *const what[] = { "?", "all", "for a moment", "for a moment, others softer", "released" };
    int type = (int)pb_get(p, n, 1, 0);
    say(s, AA_INFO, "[aa] sound focus wanted: %s", type >= 1 && type <= 4 ? what[type] : what[0]);
    s->focus_wanted = type; s->focus_at = s->host.ms(s->host.ctx);
    event(s, AA_EV_AUDIO_FOCUS, type, 0, 0);
    return;
  }
  case 0xFF: say(s, AA_ERROR, "[aa] the phone did not expect a message of ours"); return;
  case 0xFFFF: set_stage(s, AA_FAILED, "the phone cannot follow our frames"); return;
  }
}

static void ack(aa *s, int ch, int frames)
{
  u8 b[24]; pbw w;
  pb_init(&w, b, sizeof b);
  pb_int(&w, 1, s->session[ch]); pb_int(&w, 2, frames);
  send_pb(s, ch, S_ACK, &w);
}
void aa_video_done(aa *s, int frames) { if (live(s) && s->ch[CH_VIDEO].open && frames > 0) ack(s, CH_VIDEO, frames); }

static void send_video_focus(aa *s, int by_itself)
{
  u8 b[16]; pbw w;
  if (!s->ch[CH_VIDEO].open) return;
  pb_init(&w, b, sizeof b);
  pb_int(&w, 1, s->video_focus ? 1 : 2); pb_int(&w, 2, by_itself);
  send_pb(s, CH_VIDEO, S_VIDEO_FOCUS, &w);
}
/* The margins of the running picture anew, each edge for itself (the first field of what the phone calls additional video config).
 * Size and dpi of the picture stay. From the notes on Android Auto 17.3 in mrmees' open-android-auto: the phone lays itself out anew. No answer comes. */
static void send_layout(aa *s)
{
  u8 b[40], b2[32], b3[24]; pbw w, u, m;
  const aa_config *c = &s->conf;
  if (s->video_started != 1 || s->below == s->below_told || s->layout_trouble >= 2) return;
  int top = c->margin_h / 2, left = c->margin_w / 2;
  pb_init(&m, b3, sizeof b3);
  pb_int(&m, 1, top); pb_int(&m, 2, c->margin_h - top + s->below); pb_int(&m, 3, left); pb_int(&m, 4, c->margin_w - left);
  pb_init(&u, b2, sizeof b2); pb_sub(&u, 1, &m);
  pb_init(&w, b, sizeof b); pb_sub(&w, 1, &u);
  send_pb(s, CH_VIDEO, S_LAYOUT, &w);
  s->below_told = s->below; s->layout_at = s->host.ms(s->host.ctx) | 1;
  say(s, AA_INFO, "[aa] a new layout for the phone: %d lines less at the bottom", s->below);
}
void aa_layout(aa *s, int below) { s->below = below; if (live(s)) send_layout(s); }

void aa_video_focus(aa *s, int ours)
{
  if (s->video_focus == ours) return;
  s->video_focus = ours;
  say(s, AA_INFO, "[aa] the screen is %s", ours ? "the phone's" : "the car's");
  if (live(s) && s->video_started >= 0) send_video_focus(s, 1);
}

/* the map waits for the big picture: that one comes first */
static void map_focus(aa *s)
{
  u8 b[16]; pbw w;
  int seen = s->map_on && (s->n.video_frames > 0 || s->conf.map_beside);
  if (!s->map_set || !s->ch[CH_MAP].open || s->map_told == seen) return;
  if (s->map_told < 0 && !seen) return;
  s->map_told = seen;
  say(s, AA_INFO, "[aa] the map is %s", seen ? "wanted" : "not wanted");
  pb_init(&w, b, sizeof b);
  pb_int(&w, 1, seen ? 1 : 2);
  send_pb(s, CH_MAP, S_VIDEO_FOCUS, &w);
}
void aa_map(aa *s, int on) { s->map_on = on; if (live(s)) map_focus(s); }
void aa_map_again(aa *s) { if (!live(s) || !s->map_on) return; s->map_on = 0; map_focus(s); s->map_on = 1; map_focus(s); }
void aa_map_done(aa *s, int frames) { if (live(s) && s->ch[CH_MAP].open && frames > 0) ack(s, CH_MAP, frames); }

static u32 time_ms(const u8 *p)                        /* microseconds, 8 bytes -> ms, without a 64-bit division */
{
  u32 hi = (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3], lo = (u32)p[4] << 24 | p[5] << 16 | p[6] << 8 | p[7];
  u32 a = hi % 1000, b = a << 16 | lo >> 16;
  u32 q1 = b / 1000, c = (b % 1000) << 16 | (lo & 0xFFFF);
  return (q1 << 16) + c / 1000;
}

static void on_stream(aa *s, int ch, int id, const u8 *p, u32 n)
{
  int stream = ch - CH_MEDIA;                          /* for the sounds */
  u8 b[32]; pbw w;
  pb_init(&w, b, sizeof b);
  switch (id) {
  case S_DATA: case S_CONFIG_DATA: {
    u32 ts = 0;
    if (id == S_DATA) {
      if (n < 8) { say(s, AA_ERROR, "[aa] %s: data of %u bytes", channel_name[ch], n); return; }
      ts = time_ms(p); p += 8; n -= 8;
    }
    if (ch == CH_VIDEO) {
      if (id == S_DATA && !s->n.video_frames++) map_focus(s);
      s->n.video_bytes += n;
      s->host.video(s->host.ctx, p, n, ts, id == S_CONFIG_DATA);
    } else if (ch == CH_MAP) s->host.map(s->host.ctx, p, n, id == S_CONFIG_DATA);
    else if (stream >= 0 && stream < AA_STREAMS) {
      s->n.audio_bytes[stream] += n;
      if (id == S_DATA) { s->host.audio(s->host.ctx, stream, p, n); ack(s, ch, 1); }
    }
    return;
  }
  case S_SETUP:
    say(s, AA_INFO, "[aa] %s: setup, kind %d", channel_name[ch], (int)pb_get(p, n, 1, 0));
    pb_int(&w, 1, 2);                                  /* ready */
    pb_int(&w, 2, ch == CH_VIDEO ? s->conf.unacked : ch == CH_MIC ? 1 : ch == CH_MAP ? s->conf.map_ahead > 1 ? s->conf.map_ahead : 1 : 4);
    pb_int(&w, 3, 0);
    send_pb(s, ch, S_CONFIG, &w);
    if (ch == CH_VIDEO) { s->video_started = 0; s->below_told = 0; send_video_focus(s, 0); }
    if (ch == CH_MAP) { s->map_set = 1; s->map_told = -1; map_focus(s); return; }
    if (s->stage == AA_CHANNELS) set_stage(s, AA_RUNNING, 0);
    return;
  case S_START:
    s->session[ch] = (int)pb_get(p, n, 1, 0);
    say(s, AA_INFO, "[aa] %s: start, session %d, setting %d", channel_name[ch], s->session[ch], (int)pb_get(p, n, 2, 0));
    if (ch == CH_VIDEO) { s->video_started = 1; event(s, AA_EV_VIDEO, 1, 0, 0); send_layout(s); }
    else if (ch == CH_MAP) event(s, AA_EV_MAP, 1, 0, 0);
    else if (stream >= 0 && stream < AA_STREAMS) event(s, AA_EV_AUDIO, stream, 1, 0);
    return;
  case S_STOP:
    say(s, AA_INFO, "[aa] %s: stop", channel_name[ch]);
    if (ch == CH_VIDEO) { s->video_started = 0; event(s, AA_EV_VIDEO, 0, 0, 0); }
    else if (ch == CH_MAP) event(s, AA_EV_MAP, 0, 0, 0);
    else if (stream >= 0 && stream < AA_STREAMS) event(s, AA_EV_AUDIO, stream, 0, 0);
    return;
  case S_ACK: if (ch == CH_MIC) { s->mic_acked = 1; int k = (int)pb_get(p, n, 2, 1); s->mic_unacked = s->mic_unacked > k ? s->mic_unacked - k : 0; } return;
  case S_MIC_ASK: {
    int on = (int)pb_get(p, n, 1, 0);
    say(s, AA_INFO, "[aa] microphone %s", on ? "opened" : "closed");
    s->mic_unacked = s->mic_acked = 0;
    s->mic_window = (int)pb_get(p, n, 4, 2);           /* so many pieces may be under way */
    s->mic_window = s->mic_window < 1 ? 1 : s->mic_window > 24 ? 24 : s->mic_window;
    pb_int(&w, 1, 0); pb_int(&w, 2, s->session[ch]);
    send_pb(s, ch, S_MIC_ANSWER, &w);
    s->mic_open = on;
    event(s, AA_EV_MIC, on, 0, 0);
    return;
  }
  case S_VIDEO_ASK: {
    int mode = (int)pb_get(p, n, 2, 1), reason = (int)pb_get(p, n, 3, 0);
    if (ch == CH_MAP) { say(s, AA_INFO, "[aa] map: focus asked for, mode %d", mode); s->map_told = -1; map_focus(s); return; }
    say(s, AA_INFO, "[aa] the phone %s, reason %d", mode == 1 || mode == 4 ? "wants the screen" : "gives the screen back", reason);
    event(s, AA_EV_VIDEO_FOCUS, mode == 1 || mode == 4, reason, 0);
    send_video_focus(s, 0);
    return;
  }
  case S_THEME: if (ch == CH_VIDEO || ch == CH_MAP) send_int(s, ch, F_CRYPT, S_THEME_ANSWER, 1, 1); return;     /* its colours: taken note of */
  }
}

static void on_input(aa *s, int ch, int id, const u8 *p, u32 n)
{
  (void)p; (void)n;
  if (id == I_BIND) send_int(s, ch, F_CRYPT, I_BOUND, 1, 0);
}

static void on_sensor(aa *s, int id, const u8 *p, u32 n)
{
  if (id != X_ASK) return;
  int type = (int)pb_get(p, n, 1, 0);
  say(s, AA_INFO, "[aa] sensor %d wanted", type);
  send_int(s, CH_SENSOR, F_CRYPT, X_ANSWER, 1, type == SENSOR_DRIVING || type == SENSOR_NIGHT ? 0 : -1);
  if (type == SENSOR_DRIVING) { s->want_driving = 1; send_sensor(s, type, s->driving); }
  if (type == SENSOR_NIGHT) { s->want_night = 1; send_sensor(s, type, s->night); }
}

static void on_bluetooth(aa *s, int id, const u8 *p, u32 n)
{
  u8 b[16]; pbw w;
  (void)p; (void)n;
  if (id != 0x8001) return;
  pb_init(&w, b, sizeof b);
  pb_int(&w, 1, 0); pb_int(&w, 2, 1);                  /* already paired: the car's own Bluetooth sees to that */
  send_pb(s, CH_BLUETOOTH, 0x8002, &w);
}

static void copy_text(char *out, int cap, const pbr *r)
{
  int i = 0;
  for (; i < (int)r->len && i < cap - 1; i++) out[i] = (char)r->data[i];
  if (i < (int)r->len) while (i && ((u8)r->data[i] & 0xC0) == 0x80) i--;     /* no half letters at the end */
  out[i] = 0;
}
/* ---- the next turn ---- */
/* the kinds of a "maneuver" of the newer messages, 0 to 50, as signs */
static const u8 sign_of[51] = {
  0, AA_SIGN_STRAIGHT, AA_SIGN_STRAIGHT, AA_SIGN_FORK_LEFT, AA_SIGN_FORK_RIGHT, AA_SIGN_SLIGHT_LEFT, AA_SIGN_SLIGHT_RIGHT, AA_SIGN_LEFT, AA_SIGN_RIGHT, AA_SIGN_SHARP_LEFT,
  AA_SIGN_SHARP_RIGHT, AA_SIGN_U_LEFT, AA_SIGN_U_RIGHT, AA_SIGN_SLIGHT_LEFT, AA_SIGN_SLIGHT_RIGHT, AA_SIGN_LEFT, AA_SIGN_RIGHT, AA_SIGN_SHARP_LEFT, AA_SIGN_SHARP_RIGHT, AA_SIGN_U_LEFT,
  AA_SIGN_U_RIGHT, AA_SIGN_SLIGHT_LEFT, AA_SIGN_SLIGHT_RIGHT, AA_SIGN_LEFT, AA_SIGN_RIGHT, AA_SIGN_FORK_LEFT, AA_SIGN_FORK_RIGHT, AA_SIGN_MERGE, AA_SIGN_MERGE, AA_SIGN_MERGE,
  0, 0, AA_SIGN_ROUND_LEFT, AA_SIGN_ROUND_LEFT, AA_SIGN_ROUND_RIGHT, AA_SIGN_ROUND_RIGHT, AA_SIGN_STRAIGHT, AA_SIGN_FERRY, AA_SIGN_FERRY, AA_SIGN_THERE,
  AA_SIGN_THERE, AA_SIGN_THERE, AA_SIGN_THERE, AA_SIGN_ROUND_LEFT, AA_SIGN_ROUND_LEFT, AA_SIGN_ROUND_RIGHT, AA_SIGN_ROUND_RIGHT, AA_SIGN_FERRY, AA_SIGN_FERRY, AA_SIGN_FERRY, AA_SIGN_FERRY };

static int old_sign(int what, int right)               /* the older messages have the kind and the side apart */
{
  switch (what) {
  case 1: case 2: case 14: return AA_SIGN_STRAIGHT;
  case 3: return AA_SIGN_SLIGHT_LEFT + right;
  case 4: case 7: case 8: return AA_SIGN_LEFT + right;
  case 5: return AA_SIGN_SHARP_LEFT + right;
  case 6: return AA_SIGN_U_LEFT + right;
  case 9: return AA_SIGN_FORK_LEFT + right;
  case 10: return AA_SIGN_MERGE;
  case 11: case 12: case 13: return AA_SIGN_ROUND_LEFT + right;
  case 16: case 17: return AA_SIGN_FERRY;
  case 19: return AA_SIGN_THERE;
  }
  return AA_SIGN_NONE;
}

static const char *unit_name(int unit)
{
  static const char *const units[] = { "", "m", "km", "km", "mi", "mi", "ft", "yd" };
  return unit > 0 && unit < 8 ? units[unit] : "";
}

/* the first text or message with this number */
static int inner(const u8 *p, u32 n, int field, pbr *found)
{
  pbr r;
  pb_read(&r, p, n);
  while (pb_next(&r)) if (r.field == field && r.type == 2) { *found = r; return 1; }
  return 0;
}

static void lanes(aa *s, const u8 *step, u32 n)        /* see AA_EV_LANES. Twelve lanes of four arrows fit. */
{
  char t[sizeof s->lanes];
  int o = 0, count = 0;
  pbr l, d;
  pb_read(&l, step, n);
  while (count < 12 && pb_next(&l)) if (l.field == 3 && l.type == 2) {
    int arrows = 0;
    if (count++) t[o++] = ' ';
    pb_read(&d, l.data, l.len);
    while (arrows < 4 && pb_next(&d)) if (d.field == 1 && d.type == 2) {
      u32 shape = (u32)pb_get(d.data, d.len, 1, 0);
      t[o++] = (char)((pb_get(d.data, d.len, 2, 0) ? 'A' : '0') + (shape < 10 ? shape : 0));
      arrows++;
    }
    if (!arrows) t[o++] = '0';
  }
  t[o] = 0;
  if (str_eq(t, s->lanes)) return;
  memcpy(s->lanes, t, sizeof t);
  event(s, AA_EV_LANES, count, 0, t);
}

static void on_navigation(aa *s, int id, const u8 *p, u32 n)
{
  char t[160] = "", d[60] = "";
  pbr r, q, x;
  if (id == 0x8003) { int state = (int)pb_get(p, n, 1, 0); if (state != 1 && state != 3) { s->lanes[0] = 0; event(s, AA_EV_TURN, 0, 0, ""); } }     /* 1 it guides, 3 it looks for another way */
  else if (id == 0x8004) {
    int side = 0, what = 0;
    pb_read(&r, p, n);
    while (pb_next(&r)) if (r.field == 1 && r.type == 2) copy_text(t, sizeof t, &r); else if (r.field == 2) side = (int)r.v; else if (r.field == 3) what = (int)r.v;
    event(s, AA_EV_TURN, old_sign(what, side == 2), 1, t);
  } else if (id == 0x8005) {
    u32 m = (u32)pb_get(p, n, 1, 0), shown = (u32)pb_get(p, n, 3, 0);
    int unit = (int)pb_get(p, n, 4, 0);
    if (shown && unit > 0 && unit < 8) {               /* as the phone shows it, in its own unit, in thousandths */
      if (unit == 3 || unit == 5 || ((unit == 2 || unit == 4) && shown < 10000 && shown % 1000 >= 100)) fmt(d, sizeof d, "%u.%u %s", shown / 1000, shown % 1000 / 100, unit_name(unit));
      else fmt(d, sizeof d, "%u %s", shown / 1000, unit_name(unit));
    } else if (m >= 1000) fmt(d, sizeof d, "%u.%u km", m / 1000, m % 1000 / 100);
    else fmt(d, sizeof d, "%u m", m);
    event(s, AA_EV_DISTANCE, 0, 0, d);
  } else if (id == 0x8006) {                           /* the steps ahead: the first is the next */
    if (!inner(p, n, 1, &r)) return;
    int what = inner(r.data, r.len, 1, &q) ? (int)pb_get(q.data, q.len, 1, 0) : 0;
    if (inner(r.data, r.len, 2, &q) && inner(q.data, q.len, 1, &x)) copy_text(t, sizeof t, &x);
    if (!t[0] && inner(r.data, r.len, 4, &q) && inner(q.data, q.len, 1, &x)) copy_text(t, sizeof t, &x);
    event(s, AA_EV_TURN, what > 0 && what < 51 ? sign_of[what] : 0, 1, t);
    lanes(s, r.data, r.len);
  } else if (id == 0x8007) {
    if (!inner(p, n, 1, &r) || !inner(r.data, r.len, 1, &q)) return;
    int unit = (int)pb_get(q.data, q.len, 3, 0);
    if (inner(q.data, q.len, 2, &x)) { copy_text(t, 40, &x); fmt(d, sizeof d, "%s%s%s", t, unit_name(unit)[0] ? " " : "", unit_name(unit)); }
    else fmt(d, sizeof d, "%u m", (u32)pb_get(q.data, q.len, 1, 0));
    event(s, AA_EV_DISTANCE, 0, 0, d);
  }
}

static void on_playback(aa *s, int id, const u8 *p, u32 n)
{
  char t[160];
  pbr r;
  if (id == 0x8001) event(s, AA_EV_PLAYING, pb_get(p, n, 1, 0) == 2, 0, 0);
  if (id == 0x8003) {
    for (int i = 0; i < 3; i++) { t[0] = 0; if (inner(p, n, 1 + i, &r)) copy_text(t, sizeof t, &r); event(s, AA_EV_SONG, i, 0, t); }
    if (inner(p, n, 4, &r)) s->host.cover(s->host.ctx, r.data, r.len); else s->host.cover(s->host.ctx, 0, 0);
  }
}

static void on_message(aa *s, int ch, int control, const u8 *p, u32 n)
{
  if (n < 2) { say(s, AA_ERROR, "[aa] an empty message on channel %d", ch); return; }
  int id = p[0] << 8 | p[1];
  int data = !control && streams(ch) && (id == S_DATA || id == S_CONFIG_DATA || id == S_ACK);
  p += 2; n -= 2;
  if (ch >= CHANNELS) { say(s, AA_ERROR, "[aa] < channel %d, which is not ours: %x, %u bytes", ch, id, n); return; }
  note(s, 0, ch, control != 0, id);
  if (data ? s->told[ch]++ < 5 : id != M_PING && id != M_PONG) {
    char t[700];
    int raw = data || (ch == CH_CONTROL && (id == M_TLS || id == M_VERSION_ANSWER));
    if (raw) hex_text(t, sizeof t, p, n, 24); else pb_text(t, sizeof t, p, n);
    say(s, AA_DETAIL, "[aa] < %s: %s (%x), %u bytes: %s", channel_name[ch], message_name(ch, control, id), id, n, t);
  }
  if (ch == CH_CONTROL || control) on_control(s, ch, id, p, n);
  else if (streams(ch)) on_stream(s, ch, id, p, n);
  else if (ch == CH_INPUT || ch == CH_MAP_INPUT) on_input(s, ch, id, p, n);
  else if (ch == CH_SENSOR) on_sensor(s, id, p, n);
  else if (ch == CH_BLUETOOTH) on_bluetooth(s, id, p, n);
  else if (ch == CH_NAVIGATION) on_navigation(s, id, p, n);
  else if (ch == CH_PLAYBACK) on_playback(s, id, p, n);
}

/* ---- coming in ---- */
#define MESSAGE_MOST (8u * 1024 * 1024)
static void collect(void *ctx, const u8 *p, u32 n)
{
  aa *s = ctx;
  channel *c = &s->ch[s->cur];
  if (!live(s) || !n) return;
  if (c->n + n > c->cap) {
    u32 cap = c->n + n > c->total ? c->n + n : c->total;
    cap = cap < 32768 ? 32768 : cap + cap / 4;
    u8 *b = cap <= MESSAGE_MOST + MESSAGE_MOST / 4 ? s->alloc(cap) : 0;
    if (!b) { set_stage(s, AA_FAILED, "a message is too large, or there is no memory for it"); return; }
    if (c->n) memcpy(b, c->b, c->n);
    if (c->b) s->release(c->b);
    c->b = b; c->cap = cap;
  }
  memcpy(c->b + c->n, p, n);
  c->n += n;
}

static void on_frame(aa *s, int ch, int flags, u32 total, const u8 *p, u32 n)
{
  char t[260];
  s->n.in_frames++;
  if (ch >= CHANNELS) {
    /* encrypted data must pass through TLS all the same, or everything after it is unreadable */
    say(s, AA_ERROR, "[aa] a frame for channel %d, which is not ours", ch);
    if (!s->tls_on) s->n.foreign++;
    ch = CH_CONTROL; flags &= ~F_LAST;
  }
  channel *c = &s->ch[ch];
  if (flags & F_FIRST) {
    if (c->busy) say(s, AA_ERROR, "[aa] %s: a message was not finished", channel_name[ch]);
    c->n = 0; c->total = total; c->busy = 1;
  } else if (!c->busy) { say(s, AA_ERROR, "[aa] %s: the middle of a message without its start", channel_name[ch]); if (!s->tls_on) s->n.foreign++; }
  s->cur = ch;
  if (flags & F_CRYPT) {
    if (!s->tls_on) { s->n.foreign++; say(s, AA_ERROR, "[aa] an encrypted frame before TLS is up: is another program talking to the phone as well?"); return; }
    if (tls_push(&s->tls, p, n, send_tls, collect) < 0) { set_stage(s, AA_FAILED, tls_error(&s->tls, t, sizeof t)); return; }
  } else collect(s, p, n);
  if (!(flags & F_LAST)) return;
  c->busy = 0;
  if (c->total && c->total != c->n) say(s, AA_ERROR, "[aa] %s: a message of %u bytes should have had %u", channel_name[ch], c->n, c->total);
  on_message(s, ch, (flags & F_CONTROL) != 0, c->b, c->n);
}

void aa_feed(aa *s, const u8 *p, u32 n)
{
  s->n.in_bytes += n;
  s->heard = s->host.ms(s->host.ctx);
  while (n && live(s)) {
    u32 need = 4, head = 4, len = 0;
    if (s->have >= 4) {
      head = (s->frame[1] & (F_FIRST | F_LAST)) == F_FIRST ? 8 : 4;
      len = (u32)s->frame[2] << 8 | s->frame[3];
      need = head + len;
    }
    if (s->have < need) {
      u32 k = need - s->have < n ? need - s->have : n;
      memcpy(s->frame + s->have, p, k);
      s->have += k; p += k; n -= k;
      if (s->have < need || s->have == 4) {
        if (s->have != 4) continue;
        head = (s->frame[1] & (F_FIRST | F_LAST)) == F_FIRST ? 8 : 4;
        len = (u32)s->frame[2] << 8 | s->frame[3];
        if (head + len > 4) continue;
      }
    }
    u32 total = head == 8 ? (u32)s->frame[4] << 24 | (u32)s->frame[5] << 16 | (u32)s->frame[6] << 8 | s->frame[7] : 0;
    s->have = 0;
    on_frame(s, s->frame[0], s->frame[1], total, s->frame + head, len);
  }
}

/* ---- the rest ---- */
static void greet(aa *s)
{
  int v = s->conf.protocol;
  const u8 wanted[4] = { 0, (u8)(v < 10 ? 1 : v / 10), 0, (u8)(v < 1 ? 1 : v % 10) };
  post(s, CH_CONTROL, 0, M_VERSION, wanted, 4);
}

aa *aa_new(const aa_host *host, void *(*alloc)(size_t), void (*release)(void *))
{
  aa *s = alloc(sizeof *s);
  if (!s) return 0;
  s->host = *host;
  s->alloc = alloc; s->release = release;
  s->ring = alloc(RING);
  s->driving = AA_DRIVE_RESTRICTED;                    /* until the car says otherwise */
  return s->ring ? s : 0;
}

int aa_identity(aa *s, const u8 *cert, u32 cert_n, const u8 *key, u32 key_n)
{
  char why[200];
  if (id_load(&s->id, cert, cert_n, key, key_n, why, sizeof why)) { say(s, AA_ERROR, "[id] not usable: %s", why); return -1; }
  say(s, AA_INFO, "[id] %d certificate(s), first %u bytes, %s key", s->id.count, (u32)s->id.chain[0].data_len, s->id.key_type == BR_KEYTYPE_RSA ? "RSA" : "EC");
  return 0;
}

void aa_start(aa *s, const aa_config *c)
{
  u32 now = s->host.ms(s->host.ctx);
  s->conf = *c;
  s->have = 0; s->tls_on = 0; s->plain_done = 0; s->greeted_again = 0; s->talking = 0; s->voice_try = 0; s->ping_open = 0; s->first = s->last = 0;
  s->kinds = 0;
  s->map_on = 1; s->map_set = 0; s->map_told = -1;
  s->below = s->below_told = 0; s->layout_at = 0;
  s->video_started = -1; s->mic_open = 0; s->want_driving = s->want_night = 0; s->focus_wanted = 0; s->mic_window = 2; s->lanes[0] = 0;
  for (int i = 0; i < CHANNELS; i++) { s->ch[i].n = 0; s->ch[i].open = s->ch[i].busy = 0; s->session[i] = 0; s->told[i] = 0; }
  memset(&s->n, 0, sizeof s->n); memset(&s->before, 0, sizeof s->before);
  s->started = s->heard = s->summed = s->stage_at = now;
  say(s, AA_INFO, "[aa] a new session: picture %dx%d at %d, margins %d,%d, %d dpi, touch %dx%d, %d ahead, microphone %d, bluetooth %s", c->width, c->height, c->fps, c->margin_w,
      c->margin_h, c->dpi, c->touch_w, c->touch_h, c->unacked, c->mic, c->bluetooth[0] ? "offered" : "not offered");
  s->stage = AA_IDLE;
  set_stage(s, AA_VERSION, 0);
  greet(s);
}

int aa_stage_of(const aa *s) { return s->stage; }
void aa_get_counts(const aa *s, aa_counts *c) { *c = s->n; }
void aa_drop(aa *s, const char *why) { if (live(s)) set_stage(s, AA_ENDED, why); }
void aa_bye(aa *s)
{
  if (!live(s)) return;
  if (!s->tls_on) { set_stage(s, AA_ENDED, "stopped"); return; }
  send_int(s, CH_CONTROL, F_CRYPT, M_BYE, 1, 1);
}

static int key(aa *s, int code, int down, int held);
void aa_tick(aa *s)
{
  static const u32 patience[] = { 0, 25000, 15000, 15000, 15000, 20000 };
  static const char *const late[] = { "", "no answer to our greeting. Another program (the car's own Android Auto) may be talking to the phone, or the phone waits for its user",
    "the TLS handshake does not go on", "no word after the authentication: a phone that does not accept our certificate goes quiet here", "the phone does not answer", "the phone opens no picture channel" };
  if (!live(s)) return;
  u32 now = s->host.ms(s->host.ctx);
  if (s->plain_done && !s->first) { set_stage(s, AA_ENDED, "the phone said goodbye"); return; }
  if (s->stage < AA_RUNNING && now - s->stage_at > patience[s->stage]) { set_stage(s, AA_FAILED, late[s->stage]); return; }
  if (s->stage == AA_VERSION && !s->greeted_again && now - s->stage_at > 10000) {
    s->greeted_again = 1;
    say(s, AA_INFO, "[aa] no answer yet, greeting the phone once more");
    greet(s);
  }
  if (s->focus_wanted && now - s->focus_at > 1500) {   /* the car has not answered: the phone must not wait for ever */
    say(s, AA_ERROR, "[aa] no answer from the car about the sound");
    aa_audio_focus(s, AA_FOCUS_LOSS, 0);
  }
  if (s->voice_try && now - s->voice_at > 1500) {      /* asked for its assistant, and it does not listen: the other ways, as some phones may want them */
    int k = s->voice_try == 1 ? AA_KEY_SEARCH : AA_KEY_ASSIST;
    if (s->voice_try == 3) { s->voice_try = 0; say(s, AA_ERROR, "[aa] the phone does not start to listen, whichever way it is asked"); }
    else { s->voice_try++; s->voice_at = now; say(s, AA_INFO, "[aa] the phone does not listen yet: key %d, down and up", k); key(s, k, 1, 0); key(s, k, 0, 0); }
  }
  if (s->stage >= AA_CHANNELS && now - s->pinged > 2000) {
    if (s->ping_open && now - s->heard > (u32)s->conf.silence) { set_stage(s, AA_FAILED, "nothing heard from the phone any more"); return; }
    u8 b[16]; pbw w;
    pb_init(&w, b, sizeof b);
    pb_u64(&w, 1, (u64)now * 1000);
    post(s, CH_CONTROL, 0, M_PING, w.b, w.n);
    s->pinged = now; s->ping_open = 1;
  }
  if (now - s->summed >= 5000) {
    u32 t = now - s->summed;
    aa_counts *a = &s->before, *b = &s->n;
#define PER_SECOND(f) ((b->f - a->f) / (t / 100) * 10)
    say(s, AA_DETAIL, "[aa] last %u ms: in %u B/s, out %u B/s, pictures %u of %u B/s, sound %u %u %u B/s, microphone %u B/s, touches %u, ping %u ms, %u waiting", t, PER_SECOND(in_bytes),
        PER_SECOND(out_bytes), b->video_frames - a->video_frames, PER_SECOND(video_bytes), PER_SECOND(audio_bytes[0]), PER_SECOND(audio_bytes[1]), PER_SECOND(audio_bytes[2]),
        PER_SECOND(mic_bytes), b->touches - a->touches, b->ping_ms, b->queued);
#undef PER_SECOND
    s->before = s->n; s->summed = now;
  }
}

void aa_touch(aa *s, int action, int index, const aa_point *p, int n)
{
  u8 b[400], t[300], one[24]; pbw w, v, q;
  if (!live(s) || !s->ch[CH_INPUT].open || n < 1 || n > 10) return;
  pb_init(&v, t, sizeof t);
  for (int i = 0; i < n; i++) {
    int x = p[i].x < 0 ? 0 : p[i].x >= s->conf.touch_w ? s->conf.touch_w - 1 : p[i].x, y = p[i].y < 0 ? 0 : p[i].y >= s->conf.touch_h ? s->conf.touch_h - 1 : p[i].y;
    pb_init(&q, one, sizeof one);
    pb_int(&q, 1, x); pb_int(&q, 2, y); pb_int(&q, 3, p[i].id);
    pb_sub(&v, 1, &q);
  }
  pb_int(&v, 2, index); pb_int(&v, 3, action);
  pb_init(&w, b, sizeof b);
  pb_u64(&w, 1, (u64)s->host.ms(s->host.ctx) * 1000);
  pb_sub(&w, 3, &v);
  send_pb(s, CH_INPUT, I_REPORT, &w);
  if (action != AA_MOVE && s->n.touches++ < 40) say(s, AA_DETAIL, "[aa] > touch %s %d of %d at %d,%d", action == AA_DOWN || action == AA_DOWN_MORE ? "down" : "up", index, n, p[index < n ? index : 0].x, p[index < n ? index : 0].y);
}

static int key(aa *s, int code, int down, int held)
{
  u8 b[64], t[32], one[24]; pbw w, v, q;
  if (!live(s) || !s->ch[CH_INPUT].open) return 0;
  pb_init(&q, one, sizeof one);
  pb_int(&q, 1, code); pb_int(&q, 2, down); pb_int(&q, 3, 0); pb_int(&q, 4, held);
  pb_init(&v, t, sizeof t); pb_sub(&v, 1, &q);
  pb_init(&w, b, sizeof b);
  pb_u64(&w, 1, (u64)s->host.ms(s->host.ctx) * 1000);
  pb_sub(&w, 4, &v);
  send_pb(s, CH_INPUT, I_REPORT, &w);
  say(s, AA_DETAIL, "[aa] > key %d %s", code, held ? "held" : down ? "down" : "up");
  return 1;
}
void aa_key(aa *s, int code, int down) { key(s, code, down, 0); }

/* The unit's own Android Auto sends just this one message: the search key, down, as a long press. No "up" follows.
 * If the phone does not listen after that, aa_tick asks in other ways. */
int aa_voice(aa *s)
{
  if (!live(s)) return 0;
  if (s->talking || s->voice_try) return -1;
  if (!key(s, AA_KEY_SEARCH, 1, 1)) return 0;
  s->voice_try = 1; s->voice_at = s->host.ms(s->host.ctx);
  return 1;
}

void aa_audio_focus(aa *s, int state, int by_itself)
{
  static const char *const what[] = { "?", "gain", "gain for a moment", "loss", "loss, may go on softly", "loss for a moment", "media only", "guidance only" };
  u8 b[16]; pbw w;
  if (!live(s) || !s->tls_on || s->stage < AA_CHANNELS) return;
  if (!by_itself) s->focus_wanted = 0;
  pb_init(&w, b, sizeof b);
  pb_int(&w, 1, state); pb_int(&w, 2, by_itself);
  say(s, AA_INFO, "[aa] sound focus: %s%s", state > 0 && state < 8 ? what[state] : what[0], by_itself ? " (the car's doing)" : "");
  send_pb(s, CH_CONTROL, M_AUDIO_FOCUS, &w);
}

void aa_mic(aa *s, const short *pcm, int samples)
{
  static u8 b[8 + 4096];
  if (!live(s) || !s->mic_open || samples <= 0 || samples * 2 > 4096) return;
  u32 now = s->host.ms(s->host.ctx);
  /* The phone is behind: this piece is left out. After a second without an answer, on again. Only for a phone that has shown that it
   * does confirm what it gets: one that never does must not lose what is said. */
  if (s->mic_acked && s->mic_unacked >= s->mic_window) {
    if (now - s->mic_at < 1000) { s->n.mic_left_out++; return; }
    s->mic_unacked = 0;
  }
  s->mic_at = now;
  u64 us = (u64)now * 1000;
  for (int i = 0; i < 8; i++) b[i] = (u8)(us >> (56 - 8 * i));
  memcpy(b + 8, pcm, (size_t)samples * 2);
  s->mic_unacked++;
  s->n.mic_bytes += (u32)samples * 2;
  post(s, CH_MIC, F_CRYPT, S_DATA, b, 8 + samples * 2);
}
