/* tests/graph30_test.c - src/graph30.c on the PC, against stand-ins for the unit's filters, its COM and its display library.
 * The stand-ins do what was read out of the unit's files, and are strict about the order. So this shows that graph30.c does what it
 * should with them, not that the unit behaves like them. Built and run by tests/graph30.py. */
#include "../src/graph30.c"
#include <stdio.h>
#include <stdarg.h>

static int fails, checks;
static char said[1 << 16], calls[1 << 14];
static void check(const char *what, int ok) { checks++; printf("%s %s\n", ok ? "ok   " : "FAIL ", what); if (!ok) fails++; }
static void called(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(calls + strlen(calls), sizeof calls - strlen(calls) - 1, f, a); va_end(a); }

/* ---- what unit.h promises ---- */
const wchar_t *g_data = L"";
void log_line(int level, const char *f, ...)
{
  char t[600]; va_list a; (void)level;
  for (char *p = (char *)f; (p = strstr(p, "%S")); ) p[1] = 'l', memmove(p + 3, p + 2, strlen(p + 2) + 1), p[2] = 's';
  va_start(a, f); vsnprintf(t, sizeof t, f, a); va_end(a);
  if (strlen(said) + strlen(t) + 2 < sizeof said) { strcat(said, t); strcat(said, "\n"); }
}
int fmt(char *out, int cap, const char *f, ...) { va_list a; va_start(a, f); int n = vsnprintf(out, (size_t)cap, f, a); va_end(a); return n; }
static int blocks;
void *ihu_alloc(size_t n) { InterlockedIncrement((LONG *)&blocks); return calloc(1, n); }
void ihu_free(void *p) { InterlockedDecrement((LONG *)&blocks); free(p); }
static DWORD WINAPI thread_door(void *p) { return ((DWORD (*)(void *))p)(0); }
HANDLE thread_start(const char *name, DWORD (*fn)(void *), void *arg, DWORD stack, int priority) { DWORD id; (void)name; (void)arg; (void)priority; return CreateThread(0, stack, thread_door, (void *)fn, 0, &id); }

/* the one file: \Temp\AAProdigy-decoder.open */
static int file_there, file_word;
#define FILE_H ((HANDLE)0x7777)
HANDLE fake_create(const wchar_t *name, DWORD a, DWORD b, void *c, DWORD d, DWORD e, HANDLE f) { (void)name; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; file_there = 1; file_word = 0x55555555; return FILE_H; }
BOOL fake_write(HANDLE h, const void *p, DWORD n, DWORD *put, void *o) { (void)h; (void)o; memcpy(&file_word, p, n < 4 ? n : 4); *put = n; return 1; }
BOOL fake_delete(const wchar_t *name) { (void)name; file_there = 0; return 1; }
#undef CloseHandle
BOOL fake_close(HANDLE h) { return h == FILE_H ? 1 : CloseHandle(h); }
BOOL ihu_file_exists(LPCWSTR path) { (void)path; return file_there; }
void *ihu_read_file(LPCWSTR path, DWORD *size) { int *v = ihu_alloc(4); (void)path; *v = file_word; *size = 4; return v; }

/* ---- the display ---- */
static volatile int the_mode = 2, surfaces;
static void *d_make(void *o) { return o; }
static void d_end(void *o) { (void)o; }
static int d_get(void *o) { (void)o; return the_mode; }
static int d_set(void *o, int m) { (void)o; called("set %d;", m); the_mode = m; return 1; }
static void *d_surface(void *o) { surfaces++; return o; }
static void d_surface_end(void *o) { (void)o; surfaces--; }
static void d_show(void *o, int x, int y, int w, int h, int a, int b, int c, int d) { (void)o; called("show %d,%d,%d,%d,%d%d%d%d;", x, y, w, h, a, b, c, d); }
static void d_hide(void *o, int how) { (void)o; called("hide %d;", how); }
static void d_disp(void *o, int n) { (void)o; called("disp %d;", n); }
static void d_init(void *o) { (void)o; called("init;"); }

/* ---- COM and the filters: every object is one of these, and every method goes through method() ---- */
enum { GRAPH = 1, DEC, REN, BAG, ENUM, DEC_IN, DEC_OUT, REN_IN, REN_MEM, DEC_MEM, BASIC, WINDOW, OUT_SAMPLE, KINDS };
typedef struct thing { void **vt; int kind, refs, at; } thing;
static thing things[KINDS];
static struct {
  int com, made, offer_w, join, leak_events, hang, runs[2], style, dest[4], shape[2], told_w, got, in_w, in_h, bad_stream, order_bad;
  u32 address, last;
  void *relay, *relay_mem;
  HANDLE events;
} W;
static u32 picture_address = 0x40000000;
static thing *of(int kind) { things[kind].kind = kind; return &things[kind]; }
static hr query(thing *o, const guid *g, void **out)
{
  thing *t = 0;
  if (is(g, &IUNK) || (o->kind == GRAPH && is(g, &IGRAPH)) || ((o->kind == DEC || o->kind == REN) && is(g, &IFILTER)) || (o->kind >= DEC_IN && o->kind <= REN_IN && is(g, &IPIN))) t = o;
  else if (o->kind == DEC && is(g, &IBAG)) t = of(BAG);
  else if (o->kind == REN && is(g, &IBASICV)) t = of(BASIC);
  else if (o->kind == REN && is(g, &IWINDOW)) t = of(WINDOW);
  else if (o->kind == REN_IN && is(g, &IMEMIN)) t = of(REN_MEM);
  else if (o->kind == DEC_IN && is(g, &IMEMIN)) t = of(DEC_MEM);
  *out = t;
  if (!t) return E_NOIF;
  t->refs++;
  return 0;
}
static hr decode(void *sample)
{
  u8 *d = 0; int n = M(sample, 11)(sample), key = !M(sample, 7)(sample);
  static u32 word;
  M(sample, 3, u8 **)(sample, &d);
  for (int at = 0; at < n; ) { u32 k = (u32)d[at] << 24 | d[at + 1] << 16 | d[at + 2] << 8 | d[at + 3]; if (!k || at + 4 + (int)k > n) { W.bad_stream++; return 0; } at += 4 + (int)k; }
  if (!W.got && (!key || (d[4] & 31) != 7)) W.order_bad++;     /* the first one must be whole, with the stream's settings in front */
  W.got++;
  if (W.runs[0] != 2 || W.runs[1] != 2) { W.order_bad++; return 0; }
  word = picture_address;
  of(OUT_SAMPLE)->at = (int)&word;
  hr r = M(W.relay_mem, 6, void *)(W.relay_mem, of(OUT_SAMPLE));
  if (word != picture_address) W.order_bad++;                   /* the address must be as it was afterwards */
  return r;
}
static int method(thing *o, int i, int a, int b, int c, int d)
{
  if (i == 0) return query(o, (const guid *)a, (void **)b);
  if (i == 1) return ++o->refs;
  if (i == 2) return --o->refs;
  switch (o->kind * 100 + i) {
  case GRAPH * 100 + 3: called("add %d;", ((thing *)a)->kind); ((thing *)a)->refs++; return 0;
  case GRAPH * 100 + 4: ((thing *)a)->refs--; return 0;
  case GRAPH * 100 + 9: return 0;
  case DEC * 100 + 4: case REN * 100 + 4: W.runs[o->kind - DEC] = 0; called("stop %d;", o->kind); return 0;
  case DEC * 100 + 5: case REN * 100 + 5: if (W.hang == o->kind) Sleep(INFINITE); W.runs[o->kind - DEC] = 1; called("pause %d;", o->kind); return 0;
  case DEC * 100 + 6: case REN * 100 + 6: W.runs[o->kind - DEC] = 2; called("run %d;", o->kind); return 0;
  case DEC * 100 + 10: case REN * 100 + 10: of(ENUM)->at = o->kind == DEC ? DEC_IN : REN_IN; of(ENUM)->refs++; *(void **)a = of(ENUM); return 0;
  case BAG * 100 + 4: called("mode %d;", **(int **)(b + 8)); return 0;
  case ENUM * 100 + 3: { int k = o->at; if (k != DEC_IN && k != DEC_OUT && k != REN_IN) return 1; o->at = k == DEC_IN ? DEC_OUT : 0; of(k)->refs++; *(void **)b = of(k); *(u32 *)c = 1; return 0; }
  case DEC_IN * 100 + 9: case REN_IN * 100 + 9: *(u32 *)a = 0; return 0;
  case DEC_OUT * 100 + 9: *(u32 *)a = 1; return 0;
  case DEC_IN * 100 + 4: {                               /* our pin connects to the decoder's way in */
    const media_type *t = (const media_type *)b; const video_info *v = t->p;
    if (!is(&t->sub, &H264) || v->four != 0x31637661) return (int)0x8004022A;
    W.in_w = v->w; W.in_h = v->h;
    if (W.leak_events && !W.events) W.events = CreateEventW(0, 0, 0, L"AVCDECResEvent");
    return 0; }
  case DEC_OUT * 100 + 3: {                              /* the decoder offers its picture to what it believes is the renderer */
    static media_type t; static video_info v;
    if (b && W.join) return W.join;
    memset(&t, 0, sizeof t); memset(&v, 0, sizeof v);
    t.major = VIDS; t.sub = NV2X; t.format = VIDEO2; t.n = sizeof v; t.p = &v; v.w = W.offer_w ? W.offer_w : W.in_w; v.h = W.in_h; v.image = (u32)(v.w * 736 * 3 / 2);
    W.relay = (void *)a;
    hr r = M(W.relay, 4, void *, const media_type *)(W.relay, o, &t);
    if (r < 0) return r;
    if (W.join) return b ? W.join : (int)0x80040207;
    return ask(W.relay, &IMEMIN, &W.relay_mem); }
  case REN_IN * 100 + 4: { const media_type *t = (const media_type *)b; const video_info *v = t->p; W.told_w = v->w; W.shape[0] = (int)v->ax; W.shape[1] = (int)v->ay; return is(&t->sub, &NV2X) && v->four == 0x3158324E ? 0 : (int)0x8004022A; }
  case REN_IN * 100 + 5: case DEC_IN * 100 + 5: case DEC_OUT * 100 + 5: return 0;
  case BASIC * 100 + 31: if ((a | b | c | d) & 3) return (int)0x80070057; W.dest[0] = a; W.dest[1] = b; W.dest[2] = c; W.dest[3] = d; called("place %d,%d,%d,%d;", a, b, c, d); return 0;
  case WINDOW * 100 + 9: W.style = a; called("style %d;", a); return 0;
  case WINDOW * 100 + 10: *(int *)a = W.style; return 0;
  case DEC_MEM * 100 + 6: return decode((void *)a);
  case REN_MEM * 100 + 6: {
    u8 *p = 0; M((void *)a, 3, u8 **)((void *)a, &p);
    if (the_mode != 12 || W.runs[1] != 2) W.order_bad++;         /* never a picture while the plane is not ours */
    W.address = *(u32 *)p; W.last++; return 0; }
  case OUT_SAMPLE * 100 + 3: *(void **)a = (void *)o->at; return 0;
  case OUT_SAMPLE * 100 + 11: return 4;
  }
  printf("FAIL  a method nobody is known to use: kind %d, number %d\n", o->kind, i); fails++;
  return E_NOTIMP;
}
#define F(i) static int f##i(thing *o, int a, int b, int c, int d) { return method(o, i, a, b, c, d); }
F(0) F(1) F(2) F(3) F(4) F(5) F(6) F(7) F(8) F(9) F(10) F(11) F(12) F(13) F(14) F(15) F(16) F(17) F(18) F(19) F(20) F(21) F(22) F(23) F(24) F(25) F(26) F(27) F(28) F(29) F(30) F(31)
static void *table[32] = { f0, f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12, f13, f14, f15, f16, f17, f18, f19, f20, f21, f22, f23, f24, f25, f26, f27, f28, f29, f30, f31 };
static hr c_init(void *a, u32 b) { (void)a; (void)b; W.com++; return 0; }
static void c_end(void) { W.com--; }
static hr c_make(const guid *c, void *a, u32 b, const guid *i, void **out)
{
  thing *t = of(is(c, &C_GRAPH) ? GRAPH : is(c, &C_DEC) ? DEC : REN);
  (void)a; (void)b; (void)i;
  if (W.com != 1) fails++;
  W.made++; t->refs++; *out = t;
  return 0;
}
static void *c_alloc(u32 n) { return malloc(n); }
HANDLE fake_load(const wchar_t *name) { (void)name; return (HANDLE)1; }
void *fake_function(HANDLE dll, const wchar_t *name)
{
  static const struct { const wchar_t *name; void *f; } all[] = {
    { L"CoInitializeEx", c_init }, { L"CoUninitialize", c_end }, { L"CoCreateInstance", c_make }, { L"CoTaskMemAlloc", c_alloc },
    { L"??0NDeviceLibInitializer@@QAA@XZ", d_make }, { L"?Initialize@NDeviceLibInitializer@@QAAXXZ", d_init },
    { L"??0NMonitorSystem@@QAA@XZ", d_make }, { L"??1NMonitorSystem@@UAA@XZ", d_end }, { L"?GetMonitorMode@NMonitorSystem@@QAAHXZ", d_get }, { L"?SetMonitorMode@NMonitorSystem@@QAAHH@Z", d_set },
    { L"??0NVideoSurface@@QAA@XZ", d_surface }, { L"??1NVideoSurface@@UAA@XZ", d_surface_end }, { L"?Show@NVideoSurface@@QAAXHHHHHHHH@Z", d_show },
    { L"?Hide@NVideoSurface@@QAAXH@Z", d_hide }, { L"?RequestDisp@NVideoSurface@@AAAXH@Z", d_disp } };
  (void)dll;
  for (unsigned i = 0; i < sizeof all / sizeof *all; i++) if (!wcscmp(all[i].name, name)) return all[i].f;
  return 0;
}

/* ---- a phone's stream ---- */
static u8 stream[4096]; static int bit_at;
static void put(u32 v, int n) { while (n--) { if (v >> n & 1) stream[bit_at >> 3] |= (u8)(0x80 >> (bit_at & 7)); bit_at++; } }
static void put_ue(u32 v) { int n = 0; v++; while (v >> (n + 1)) n++; put(0, n); put(v, n + 1); }
static int settings_of(int w, int h)                   /* start code, the settings for w x h, start code, the second settings */
{
  memset(stream, 0, sizeof stream); stream[3] = 1; bit_at = 32;
  put(0x67, 8); put(66, 8); put(0, 8); put(31, 8); put_ue(0); put_ue(0); put_ue(0); put_ue(0); put_ue(1); put(0, 1); put_ue((u32)w / 16 - 1); put_ue((u32)(h + 15) / 16 - 1); put(1, 1); put(1, 1); put(0, 1); put(0, 1); put(1, 1);
  int n = (bit_at + 7) / 8;
  memcpy(stream + n, "\0\0\0\1\x68\xCE\x38\x80", 8);
  return n + 8;
}
static void picture(int whole) { u8 p[300] = { 0, 0, 0, 1, (u8)(whole ? 0x65 : 0x41), 0x88 }; memset(p + 6, 0x5A, sizeof p - 6); graph30_give(p, sizeof p); }
static int until(volatile int *what, int is_, int ms) { for (int t = 0; t < ms && *what != is_; t += 5) Sleep(5); return *what == is_; }
static int until_state(int s, int ms) { for (int t = 0; t < ms && graph30_state() != s; t += 5) Sleep(5); return graph30_state() == s; }
static int refs(void) { int n = 0; for (int i = 1; i < KINDS; i++) if (i != OUT_SAMPLE) n += things[i].refs; return n; }
static void fresh(void) { for (int i = 0; i < KINDS; i++) things[i].vt = table, things[i].refs = 0; HANDLE e = W.events; memset(&W, 0, sizeof W); W.events = e; calls[0] = said[0] = 0; }

int main(void)
{
  int n;
  setvbuf(stdout, 0, _IONBF, 0);

  /* 1: a good day */
  fresh();
  check("opens: joined", graph30_open(1280, 720, 320, 640, 748, 856) == 1 && graph30_state() == G30_READY);
  check("the display's library was started once, and nothing else was done to the display", !strcmp(calls, "init;add 2;mode 1;add 3;") || !strcmp(calls, "init;mode 1;add 2;add 3;"));
  check("the decoder was promised the whole stream, the renderer the middle of it in the shape of the place", W.in_w == 1280 && W.in_h == 720 && W.told_w == 640 && W.shape[0] == 561 && W.shape[1] == 560 && graph30_rows() == 840);
  check("the file that says the decoder is open is there", file_there && file_word == -1);
  n = settings_of(1280, 720); graph30_give(stream, (u32)n); picture(1);
  Sleep(300);
  check("nothing runs and nothing is shown before the picture has a place", !W.got && !W.runs[0] && the_mode == 2 && !strstr(calls, "show"));
  calls[0] = 0;
  graph30_place(10, 56, 748, 856);
  check("with a place the picture comes up", until_state(G30_PICTURE, 3000));
  check("in the order of the unit's own players: Show, RequestDisp(3), the mode; then the place, the way of drawing, and the start",
        !strcmp(calls, "show 10,56,748,856,0000;disp 3;set 12;place 0,0,748,840;style 0;style 5;pause 2;pause 3;run 2;run 3;"));
  check("the renderer gets the address of column 320, and the decoder's own stays as it was", W.address == picture_address + 320 && !W.order_bad && !W.bad_stream);
  check("while it is up the file holds the display's old mode", file_there && file_word == 2);
  for (int i = 0; i < 5; i++) { picture(0); Sleep(20); }
  Sleep(100);
  check("every picture reaches the renderer", W.last == 6 && graph30_shown() == 6);

  calls[0] = 0; the_mode = 7;                           /* the camera, say, takes the display */
  check("another mode on the display: the picture steps aside", until(&surfaces, 0, 1000) && graph30_state() == G30_READY);
  check("and the mode that is not ours is left alone", !strcmp(calls, "disp 0;hide 1;") && the_mode == 7);
  n = (int)W.last; picture(0); picture(0); Sleep(400);
  check("nothing is drawn meanwhile, and no whole picture is asked for", (int)W.last == n && !graph30_wants_key() && the_mode == 7);
  calls[0] = 0; the_mode = 2;
  for (n = 0; n < 400 && !graph30_wants_key(); n++) Sleep(10);
  check("when the old mode is back, a whole picture is asked for", n < 400);
  picture(0); Sleep(50); check("a part picture does not bring it up", the_mode == 2);
  picture(1);
  check("and with it the picture is back by itself", until_state(G30_PICTURE, 2000) && !strcmp(calls, "show 10,56,748,856,0000;disp 3;set 12;") && !W.order_bad);

  calls[0] = 0; graph30_place(0, 0, 0, 0);
  check("no place: away at once, the old mode first", !strcmp(calls, "set 2;disp 0;hide 1;") && the_mode == 2 && file_word == -1);
  graph30_place(10, 56, 748, 856); picture(1);
  check("and back", until_state(G30_PICTURE, 2000));
  /* seen in a car: the phone was faster than the window, its first whole picture was thrown away, and the next one was refused */
  graph30_place(0, 0, 0, 0); until(&surfaces, 0, 1000);
  picture(1); picture(0); graph30_place(10, 56, 0, 0); Sleep(150);
  graph30_place(10, 56, 748, 856);
  check("a whole picture that came before the place is kept, and shown without asking for another", until_state(G30_PICTURE, 2000) && !graph30_wants_key());
  calls[0] = 0;
  check("closes", graph30_close() && graph30_state() == G30_NONE);
  check("the display is as it was, the renderer was stopped before the decoder", the_mode == 2 && strstr(calls, "set 2;disp 0;hide 1;") == calls && strstr(calls, "stop 3;stop 2;"));
  check("everything is given back: references, COM, memory, the file", !refs() && !W.com && !blocks && !file_there && !surfaces);

  /* 2: the car itself */
  fresh(); the_mode = 12;
  check("the car's own picture is up: nothing is made", graph30_open(1280, 720, 320, 640, 748, 856) == -1 && !W.made && the_mode == 12 && !calls[0]);
  the_mode = 2; file_there = 1;
  check("a program died with the decoder open: nothing is made", graph30_open(1280, 720, 320, 640, 748, 856) == -1 && !W.made);
  file_there = 0;
  HANDLE e = CreateEventW(0, 0, 0, L"AVCDECResEvent");
  check("the decoder's events are there, so it is at work elsewhere: nothing is made", graph30_open(1280, 720, 320, 640, 748, 856) == -1 && !W.made);
  CloseHandle(e);

  /* 3: the decoder as it was after another program had been ended with its picture up */
  fresh(); W.offer_w = 640; W.join = (int)0x80004005;
  check("half the width and no joining: it fails", graph30_open(1280, 720, 320, 640, 748, 856) == 0 && strstr(graph30_error(), "80004005"));
  graph30_close();
  check("and lets everything go in order, the display untouched", !refs() && !W.com && !blocks && !file_there && !strstr(calls, "show") && !strstr(calls, "set") && !strstr(calls, "run") && the_mode == 2);
  fresh(); W.offer_w = 640;
  check("another size alone is refused as well", graph30_open(1280, 720, 320, 640, 748, 856) == 0 && strstr(graph30_error(), "another size") && graph30_close() && !refs());

  /* 4: a phone that sends another size; a decoder that keeps its events */
  fresh(); W.leak_events = 1;
  check("opens again", graph30_open(1280, 720, 320, 640, 748, 856) == 1);
  n = settings_of(800, 480); graph30_give(stream, (u32)n);
  check("another size than agreed: failed, and said", graph30_state() == G30_FAILED && strstr(said, "the stream itself says 800x480"));
  graph30_close();
  check("events that our own filters left behind do not keep us out", graph30_open(1280, 720, 320, 640, 748, 856) == 1 && strstr(said, "stay behind"));
  graph30_close(); CloseHandle(W.events); W.events = 0;

  /* 5: a filter that never answers */
  fresh(); W.hang = REN;
  graph30_open(1280, 720, 320, 640, 748, 856); graph30_place(10, 56, 748, 856); n = settings_of(1280, 720); graph30_give(stream, (u32)n); picture(1);
  check("the plane comes up, the renderer hangs", until((volatile int *)&the_mode, 12, 2000));
  DWORD t = GetTickCount();
  graph30_place(0, 0, 0, 0);
  check("the picture is still taken away at once", the_mode == 2 && GetTickCount() - t < 300);
  check("closing gives up after a while, and the file stays: the decoder may still be open", !graph30_close() && file_there && graph30_open(1280, 720, 320, 640, 748, 856) != 1);

  printf("%d checks, %d failed\n", checks, fails);
  if (fails) printf("%s\n%s\n", calls, said);
  return fails != 0;
}
