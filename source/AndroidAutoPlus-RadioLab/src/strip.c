/* strip.c - see strip.h. The letters are pictures made beforehand (letters.h), so nothing of the unit is asked for them. */
#include "strip.h"
#include "cluster.h"
#include "letters.h"

enum { BACK = 0x1A2444, INK = 0xFFFFFF, VEIL = 200, EDGE = 18, ROUND = 16 };
static u32 dot[STRIP_H][STRIP_W];                   /* colour, and in the top byte how much of it covers the map */
static int there;
typedef struct { const letter *l; int n, high; const u8 *shade; } font;
static const font far_font = { large, LARGE_N, LARGE_H, large_shade }, road_font = { small, SMALL_N, SMALL_H, small_shade };

static u32 mix(u32 a, u32 b, u32 k)                    /* k of 256 of b */
{
  u32 rb = ((a & 0xFF00FF) * (256 - k) + (b & 0xFF00FF) * k) >> 8 & 0xFF00FF, g = ((a & 0xFF00) * (256 - k) + (b & 0xFF00) * k) >> 8 & 0xFF00;
  return rb | g;
}

static u32 next_code(const char **t)                   /* UTF-8. What is broken becomes a question mark */
{
  const u8 *p = (const u8 *)*t;
  u32 c = *p++;
  int more = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
  if (more < 0) c = '?';
  else if (more) { c &= 0x3Fu >> more; while (more-- > 0) { if ((*p & 0xC0) != 0x80) { c = '?'; break; } c = c << 6 | (*p++ & 0x3F); } }
  *t = (const char *)p;
  return c;
}
static const letter *find(const font *f, u32 c)
{
  int a = 0, b = f->n;                                 /* they are in order */
  while (a < b) { int m = (a + b) / 2; if (f->l[m].code < c) a = m + 1; else b = m; }
  return a < f->n && f->l[a].code == c ? f->l + a : c == '?' ? f->l : find(f, '?');
}
static int length(const font *f, const char *t) { int w = 0; while (*t) w += find(f, next_code(&t))->step; return w; }

static void blot(const u8 *shade, int w, int h, int x, int y, u32 ink)     /* a picture in shades, laid on */
{
  int row = 0;
  for (int r = 0; r < h; r++, row += w) for (int c = 0; c < w; c++) {
    u32 s = shade[(row + c) >> 1] >> ((row + c) & 1) * 4 & 15;
    int ax = x + c, ay = y + r;
    if (!s || ax < 0 || ax >= STRIP_W || ay < 0 || ay >= STRIP_H) continue;
    u32 k = s * 17 + (s >> 3), old = dot[ay][ax], a = old >> 24;
    a += (255 - a) * k >> 8;
    dot[ay][ax] = a << 24 | mix(old & 0xFFFFFF, ink, k);
  }
}
static void print(const font *f, const char *t, int x, int y)     /* what does not fit ends in three dots */
{
  const letter *dots = find(f, 0x2026);
  int end = STRIP_W - EDGE, cut = x + length(f, t) > end;
  if (cut) end -= dots->step;
  while (*t) {
    const letter *l = find(f, next_code(&t));
    if (cut && x + l->step > end) { l = dots; t = ""; }
    blot(f->shade + l->at, l->step + 2, f->high, x - 1, y, INK);
    x += l->step;
  }
}

int strip_set(int sign, const char *distance, const char *road)
{
  static int was = -1;
  static char d[60], r[170];
  if (sign < 0 || sign >= AA_SIGNS) sign = 0;
  if (sign == was && str_eq(d, distance) && str_eq(r, road)) return there;
  was = sign;
  fmt(d, sizeof d, "%s", distance); fmt(r, sizeof r, "%s", road);
  there = sign || d[0] || r[0];
  if (!there) return 0;
  for (int j = 0; j < STRIP_H; j++) for (int i = 0; i < STRIP_W; i++) {
    int cx = i < ROUND ? ROUND - i : i >= STRIP_W - ROUND ? i - (STRIP_W - ROUND - 1) : 0, cy = j < ROUND ? ROUND - j : j >= STRIP_H - ROUND ? j - (STRIP_H - ROUND - 1) : 0;
    dot[j][i] = (cx && cy && cx * cx + cy * cy > ROUND * ROUND ? 0 : (u32)VEIL << 24) | BACK;
  }
  int x = EDGE;
  if (sign) { blot(sign_shade + (sign - 1) * SIGN_SIDE * SIGN_SIDE / 2, SIGN_SIDE, SIGN_SIDE, x, (STRIP_H - SIGN_SIDE) / 2, INK); x += SIGN_SIDE + 16; }
  if (d[0]) print(&far_font, d, x, r[0] ? 6 : (STRIP_H - LARGE_H) / 2);
  if (r[0]) print(&road_font, r, x, d[0] ? 46 : (STRIP_H - SMALL_H) / 2);
  return 1;
}

void strip_row(int y, u32 *line, int from, int to)
{
  if (!there || y < STRIP_Y || y >= STRIP_Y + STRIP_H) return;
  const u32 *s = dot[y - STRIP_Y];
  for (int i = 0, x = STRIP_X; i < STRIP_W; i++, x++) {
    u32 a = s[i] >> 24;
    if (a && x >= from && x < to) line[x] = 0xFF000000u | mix(line[x] & 0xFFFFFF, s[i] & 0xFFFFFF, a + (a >> 7));
  }
}
