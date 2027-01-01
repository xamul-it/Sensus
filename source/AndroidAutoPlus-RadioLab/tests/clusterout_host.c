/* clusterout_host.c - src/clusterout.c on the PC, against a stand-in for the unit's GraphicsLib.dll. Run by tests/clusterout.py.
 *
 *   clusterout_host <picture file> <result file> key=value ...
 *
 * Every call that reaches the stand-in is printed, in order. The keys make it answer wrongly at one place, see `knob`. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/clusterout.c"

enum { PAD = 4096, A = 0x7E000000u, B = 0x7E200000u };
static int n_arg; static char **arg;
static int knob(const char *name, int otherwise)
{
  size_t n = strlen(name);
  for (int i = 0; i < n_arg; i++) if (!strncmp(arg[i], name, n) && arg[i][n] == '=') return atoi(arg[i] + n + 1);
  return otherwise;
}
static const char *knob_text(const char *name)
{
  size_t n = strlen(name);
  for (int i = 0; i < n_arg; i++) if (!strncmp(arg[i], name, n) && arg[i][n] == '=') return arg[i] + n + 1;
  return "";
}

/* ---- the unit ---- */
const wchar_t *g_data = L"data\\", *g_app = L"app\\";
void *(*copy_fast)(void *, const void *, size_t) = memcpy;
static int rows;                                       /* how many were painted by it. The real one is tests/convert.py's */
void row_to_bgra(u32 *to, const u8 *y, const u8 *u, const u8 *v, int n) { rows++; if (n & 15) printf("WRONG: a row of %d points\n", n); for (int i = 0; i < n; i++) to[i] = POINT(y[i], u[i >> 1], v[i >> 1]); }
static u32 now = 1000;
static int file;                                       /* the marker is there */
void log_line(int level, const char *f, ...) { char t[400]; va_list ap; va_start(ap, f); fmt_v(t, sizeof t, f, ap); va_end(ap); printf("log %d %s\n", level, t); }
void log_flush(void) { printf("log_flush\n"); }
DWORD t_tick(void) { return now; }
int t_name(wchar_t *to, const wchar_t *f, ...) { (void)f; wcscpy(to, L"data\\display.try"); return 16; }
BOOL t_exists(const wchar_t *name) { (void)name; return file; }
HANDLE t_create(const wchar_t *name, DWORD a, DWORD s, void *sec, DWORD how, DWORD flags, HANDLE like)
{
  (void)name; (void)a; (void)s; (void)sec; (void)how; (void)like;
  printf("file+ %s\n", flags & 0x80000000u ? "through" : "lazy"); file = 1;
  return (HANDLE)1;
}
BOOL t_write(HANDLE h, const void *p, DWORD n, DWORD *put, void *later) { (void)h; (void)p; (void)later; *put = n; return 1; }
BOOL t_flush(HANDLE h) { (void)h; return 1; }
BOOL t_close(HANDLE h) { (void)h; return 1; }
BOOL t_delete(const wchar_t *name) { (void)name; printf("file-\n"); file = 0; return 1; }

/* ---- GraphicsLib ---- */
static u8 *buffer[2];
static u32 address[2] = { A, B };
static int front, flips, shows, made, is_open, is_shown, views_made, views_open;
static void *the_surface;
static void s_make(void *o) { printf("make\n"); made++; the_surface = o; memset(o, 0xEE, knob("object", 0xD4)); }
static void s_end(void *o) { printf("end%s\n", o == the_surface ? "" : " OTHER"); made--; is_open = 0; }
static int s_open(void *o, int a, int b) { (void)o; printf("open %d %d\n", a, b); int r = knob("open", 1); is_open = r == 1; return r; }
static u32 checksum(const u8 *p) { u32 s = 0; for (int i = 0; i < BYTES; i += 4) s = s * 31 + *(const u32 *)(p + i); return s; }
static u32 shown_sum;
static void s_show(void *o, int a) { (void)o; printf("show %d\n", a); is_shown = 1; shows++; shown_sum = checksum(buffer[front]); }
static void s_hide(void *o, int a) { (void)o; printf("hide %d\n", a); is_shown = 0; }
static void s_flip(void *o, int a, int b)
{
  (void)o;
  if (flips < 3 || knob("all", 0)) printf("flip %d %d\n", a, b);
  if (is_shown && checksum(buffer[front]) != shown_sum) printf("TEAR: the buffer on the display was written\n");
  front ^= 1; flips++; shown_sum = checksum(buffer[front]);
  if (knob("slow", 0) && flips >= knob("slow", 0)) now += 600;
}
static void s_wait(void *o) { (void)o; if (flips <= 3 || knob("all", 0)) printf("wait\n"); now += 16; }
static int s_width(void *o) { (void)o; printf("width\n"); return knob("width", 640); }
static int s_height(void *o) { (void)o; printf("height\n"); return knob("height", 480); }
static int has_memory(void) { return !knob("late", 0) || is_shown; }
static u32 s_front(void *o)
{
  (void)o;
  if (!has_memory()) return 0;
  if (knob("front", -1) != -1) return (u32)knob("front", 0);
  if (knob("stuck", 0) && flips >= knob("stuck", 0)) return address[front ^ 1];
  return address[front];
}
static u32 s_back(void *o)
{
  (void)o;
  if (!has_memory()) return 0;
  if (knob("same", 0)) return address[front];
  if (knob("near", 0)) return address[front] + 4096;
  if (knob("foreign", 0) && flips >= knob("foreign", 0)) return 0x7F000000u;
  return address[front ^ 1];
}
static void v_make(void *o) { printf("view_make\n"); views_made++; memset(o, 0xEE, knob("view_object", 0x40)); }
static void v_end(void *o) { (void)o; printf("view_end\n"); views_made--; }
static int v_open(void *o, u32 at, u32 n, u32 *to)
{
  (void)o;
  static int count;
  int i = at == address[0] ? 0 : at == address[1] ? 1 : -1;
  printf("view %x %u\n", at, n);
  if (++count == knob("view", 0)) return 0;
  if (count == knob("null", 0)) { *to = 0; views_open++; return 1; }
  if (i < 0 || n != BYTES) { printf("WRONG: a view of memory that is not the surface's\n"); return 0; }
  views_open++;
  *to = knob("one", 0) ? (u32)(size_t)buffer[0] : (u32)(size_t)buffer[i];
  return 1;
}
static int v_close(void *o) { (void)o; printf("view_close\n"); views_open--; return 1; }
static DWORD s_query(const void *p, region *m, DWORD n)
{
  static int count;
  if (n != 28) printf("WRONG: the size of the answer\n");
  if (++count == knob("query", 0)) return 0;
  m->base = (void *)((size_t)p & ~(size_t)4095);
  m->size = (u32)((const u8 *)p - (const u8 *)m->base) + BYTES - (count == knob("short", 0) ? 4096 : 0);
  m->state = count == knob("free", 0) ? 0x2000 : 0x1000;
  m->protect = count == knob("readonly", 0) ? 0x202 : count == knob("guard", 0) ? 0x304 : 0x204;
  return n;
}

static const struct { const char *name; void *f; } exports[] = {
  { "??0NPrimarySurface@@QAA@XZ", s_make }, { "??1NPrimarySurface@@UAA@XZ", s_end }, { "?Open@NPrimarySurface@@QAAHHH@Z", s_open },
  { "?Show@NPrimarySurface@@QAAXH@Z", s_show }, { "?Hide@NPrimarySurface@@QAAXH@Z", s_hide }, { "?Flip@NPrimarySurface@@QAAXHH@Z", s_flip },
  { "?WaitForFlipDone@NPrimarySurface@@QAAXXZ", s_wait }, { "?GetWidth@NSurface@@QAAHXZ", s_width }, { "?GetHeight@NSurface@@QAAHXZ", s_height },
  { "?GetCurrentDisplayingAddress@NSurface@@QAAKXZ", s_front }, { "?GetCurrent3DRenderAddress@NSurface@@QAAKXZ", s_back },
  { "??0NUGMAccess@@QAA@XZ", v_make }, { "??1NUGMAccess@@UAA@XZ", v_end }, { "?Open@NUGMAccess@@QAAHKKPAK@Z", v_open }, { "?Close@NUGMAccess@@QAAHXZ", v_close },
  { "VirtualQuery", s_query } };
HANDLE dll_load(const char *name)
{
  printf("load %s\n", name);
  return knob("nodll", 0) && strstr(name, "GraphicsLib") ? 0 : (HANDLE)2;
}
void *dll_function(HANDLE dll, const char *name)
{
  (void)dll;
  if (*knob_text("missing") && strstr(name, knob_text("missing"))) return 0;
  for (unsigned i = 0; i < sizeof exports / sizeof *exports; i++) if (!strcmp(exports[i].name, name)) return exports[i].f;
  printf("WRONG: asked for %s\n", name);
  return 0;
}

int main(int argc, char **argv)
{
  static int head[8];
  static cluster_picture p;
  if (argc < 3) return 2;
  n_arg = argc - 3; arg = argv + 3;
  setvbuf(stdout, 0, _IONBF, 0);
  FILE *in = fopen(argv[1], "rb");
  if (!in || fread(head, 4, 8, in) != 8) return 2;
  int y_n = head[2] * head[1], c_n = head[3] * ((head[1] + 1) / 2);
  u8 *planes = malloc((size_t)(y_n + 2 * c_n));
  if (fread(planes, 1, (size_t)(y_n + 2 * c_n), in) != (size_t)(y_n + 2 * c_n)) return 2;
  fclose(in);
  p.w = head[0]; p.h = head[1]; p.y_row = head[2]; p.uv_row = head[3]; p.y = planes; p.u = planes + y_n; p.v = p.u + c_n;
  for (int i = 0; i < 2; i++) {
    u8 *all = malloc(BYTES + 2 * PAD + 4096);
    all += 4096 - ((size_t)all & 4095);
    memset(all, 0xA5, BYTES + 2 * PAD);
    buffer[i] = all + PAD;
    for (int k = 0; k < BYTES; k++) buffer[i][k] = (u8)(k * 7 + i);        /* what the car left there */
  }
  file = knob("marker", 0);
  if (knob("check", 0)) clusterout_check();
  if (knob("dare", 0)) clusterout_dare();
  printf("held %d\n", clusterout_held());
  if (*knob_text("road") || knob("sign", 0)) printf("strip %d\n", strip_set(knob("sign", 0), knob_text("distance"), knob_text("road")));
  int rounds = knob("rounds", 1), pictures_n = knob("pictures", 3), result = 0;
  for (int round = 0; round < rounds; round++) {
    int ok = clusterout_open();
    printf("opened %d\n", ok);
    shown_sum = checksum(buffer[front]);               /* a surface that had to be shown to have memory is made black while it is shown */
    if (knob("twice", 0)) printf("opened %d\n", clusterout_open());
    for (int i = 0; ok && i < pictures_n; i++) {
      now += knob("ms", 33);
      result = clusterout_draw(knob("nopicture", 0) ? 0 : &p, head[4], head[5], head[6], head[7]);
      if (i < 3 || !result || knob("all", 0)) printf("drawn %d\n", result);
      if (!result) break;
    }
    if (round == rounds - 1 && result) {
      FILE *out = fopen(argv[2], "wb");
      fwrite(buffer[front], 1, BYTES, out);
      fclose(out);
    }
    if (!knob("noclose", 0)) { clusterout_close(); printf("closed\n"); }
    if (knob("after", 0)) printf("drawn %d\n", clusterout_draw(&p, head[4], head[5], head[6], head[7]));
  }
  for (int i = 0; i < 2; i++) for (int k = 0; k < PAD; k++) if (buffer[i][-1 - k] != 0xA5 || buffer[i][BYTES + k] != 0xA5) { printf("OVERRUN of buffer %d\n", i); break; }
  int dark = 1;
  for (int i = 0; i < 2; i++) for (int k = 0; k < BYTES; k += 4) if (*(u32 *)(buffer[i] + k) != 0xFF000000u) dark = 0;
  printf("left: objects %d, open %d, shown %d, views made %d, views open %d, marker %d, flips %d, shows %d, dark %d, rows %d\n", made, is_open, is_shown, views_made, views_open, file, flips, shows, dark, rows);
  return 0;
}
