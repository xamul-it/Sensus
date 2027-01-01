#include "util.h"

int fmt_v(char *out, int cap, const char *f, va_list ap)
{
  int o = 0;
#define PUT(c) do { if (o < cap - 1) out[o] = (char)(c); o++; } while (0)
  for (; *f; f++) {
    if (*f != '%') { PUT(*f); continue; }
    int zero = 0, width = 0;
    f++;
    if (*f == '0') zero = 1;
    while (*f >= '0' && *f <= '9') width = width * 10 + *f++ - '0';
    if (!*f) break;
    if (*f == 's') { const char *s = va_arg(ap, const char *); if (!s) s = "(null)"; while (*s) { PUT(*s); s++; } }
    else if (*f == 'S') { const u16 *s = va_arg(ap, const u16 *); if (s) while (*s) { PUT(*s < 127 && *s > 31 ? *s : '?'); s++; } }
    else if (*f == 'c') { int c = va_arg(ap, int); PUT(c); }
    else if (*f == 'd' || *f == 'u' || *f == 'x') {
      u32 v = va_arg(ap, u32), base = *f == 'x' ? 16 : 10;
      char t[12]; int n = 0, neg = *f == 'd' && (int)v < 0;
      if (neg) v = 0u - v;
      do { u32 d = v % base; t[n++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); v /= base; } while (v);
      if (neg) PUT('-');
      for (int k = n + neg; k < width; k++) PUT(zero ? '0' : ' ');
      while (n) PUT(t[--n]);
    } else PUT(*f);
  }
#undef PUT
  if (o > cap - 1) o = cap - 1;
  if (cap > 0) out[o] = 0;
  return o;
}

int fmt(char *out, int cap, const char *f, ...)
{
  va_list ap;
  va_start(ap, f);
  int n = fmt_v(out, cap, f, ap);
  va_end(ap);
  return n;
}

int str_eq(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }

int str_int(const char *s, int otherwise)
{
  int neg = 0, v = 0, any = 0;
  while (*s == ' ') s++;
  if (*s == '-') { neg = 1; s++; }
  for (; *s >= '0' && *s <= '9'; s++) { v = v * 10 + *s - '0'; any = 1; }
  return any ? neg ? -v : v : otherwise;
}

const char *hex_text(char *out, int cap, const u8 *p, u32 n, u32 most)
{
  int o = 0;
  u32 i;
  out[0] = 0;
  for (i = 0; i < n && i < most && o < cap - 8; i++) o += fmt(out + o, cap - o, i ? " %02x" : "%02x", p[i]);
  if (i < n) fmt(out + o, cap - o, " ...");
  return out;
}

/* ---- writing ---- */
void pb_init(pbw *w, u8 *b, int cap) { w->b = b; w->n = 0; w->cap = cap; }
static void put(pbw *w, u8 c) { if (w->n < 0) return; if (w->n >= w->cap) { w->n = -1; return; } w->b[w->n++] = c; }
static void varint(pbw *w, u64 v) { while (v > 127) { put(w, (u8)(v | 128)); v >>= 7; } put(w, (u8)v); }
void pb_u64(pbw *w, int field, u64 v) { varint(w, (u64)field << 3); varint(w, v); }
void pb_int(pbw *w, int field, int v) { pb_u64(w, field, (u64)(int64_t)v); }
void pb_bytes(pbw *w, int field, const u8 *p, int n)
{
  varint(w, (u64)field << 3 | 2);
  varint(w, (u64)(n < 0 ? 0 : n));
  for (int i = 0; i < n; i++) put(w, p[i]);
}
void pb_str(pbw *w, int field, const char *s) { pb_bytes(w, field, (const u8 *)s, (int)strlen(s)); }
void pb_sub(pbw *w, int field, const pbw *sub) { if (sub->n < 0) { w->n = -1; return; } pb_bytes(w, field, sub->b, sub->n); }
void pb_packed(pbw *w, int field, const int *v, int n)
{
  u8 t[160];
  pbw s;
  pb_init(&s, t, sizeof t);
  for (int i = 0; i < n; i++) varint(&s, (u64)(int64_t)v[i]);
  pb_sub(w, field, &s);
}

/* ---- reading ---- */
void pb_read(pbr *r, const u8 *p, u32 n) { memset(r, 0, sizeof *r); r->p = p; r->end = p + n; }
static int get(pbr *r, u64 *v)
{
  int shift = 0;
  *v = 0;
  while (r->p < r->end && shift < 64) {
    u8 c = *r->p++;
    *v |= (u64)(c & 127) << shift;
    if (!(c & 128)) return 1;
    shift += 7;
  }
  r->bad = 1;
  return 0;
}
int pb_next(pbr *r)
{
  u64 k;
  if (r->bad || r->p >= r->end || !get(r, &k)) return 0;
  r->field = (int)(k >> 3); r->type = (int)(k & 7); r->v = 0; r->data = r->p; r->len = 0;
  if (!r->field) { r->bad = 1; return 0; }
  if (r->type == 0) return get(r, &r->v);
  if (r->type == 2) {
    if (!get(r, &k)) return 0;
    if (k > (u64)(r->end - r->p)) { r->bad = 1; return 0; }
    r->data = r->p; r->len = (u32)k; r->p += r->len;
    return 1;
  }
  int n = r->type == 1 ? 8 : r->type == 5 ? 4 : 0;
  if (!n || r->end - r->p < n) { r->bad = 1; return 0; }
  for (int i = 0; i < n; i++) r->v |= (u64)r->p[i] << 8 * i;
  r->len = (u32)n; r->p += n;
  return 1;
}
u64 pb_get(const u8 *p, u32 n, int field, u64 otherwise)
{
  pbr r;
  pb_read(&r, p, n);
  while (pb_next(&r)) if (r.field == field) return r.v;
  return otherwise;
}

/* could these bytes be a message of their own? Only then are they shown as one. */
static int looks_nested(const u8 *p, u32 n)
{
  pbr r;
  int count = 0;
  if (!n) return 0;
  pb_read(&r, p, n);
  while (pb_next(&r)) { if (r.field > 40) return 0; count++; }
  return !r.bad && count > 0;
}
static int text_of(char *out, int cap, const u8 *p, u32 n, int depth)
{
  pbr r;
  int o = 0;
  if (cap > 0) out[0] = 0;
  pb_read(&r, p, n);
  while (pb_next(&r) && o < cap - 24) {
    if (o) out[o++] = ' ';
    o += fmt(out + o, cap - o, "%d:", r.field);
    if (r.type != 2) {
      if (r.v >> 32 && (r.v >> 32) != 0xFFFFFFFFu) o += fmt(out + o, cap - o, "0x%x%08x", (u32)(r.v >> 32), (u32)r.v);
      else o += fmt(out + o, cap - o, "%d", (u32)r.v);
      continue;
    }
    int text = r.len > 0;
    for (u32 i = 0; i < r.len; i++) if (r.data[i] < 32 || r.data[i] > 126) { text = 0; break; }
    if (text) o += fmt(out + o, cap - o, "\"%u\"", r.len);     /* names, titles, streets: only how long they are */
    else if (depth < 5 && looks_nested(r.data, r.len)) {
      out[o++] = '{';
      o += text_of(out + o, cap - o - 2, r.data, r.len, depth + 1);
      out[o++] = '}'; out[o] = 0;
    } else o += fmt(out + o, cap - o, "[%u bytes]", r.len);
  }
  if (r.bad && o < cap - 16) o += fmt(out + o, cap - o, " (rest unreadable)");
  return o;
}
int pb_text(char *out, int cap, const u8 *p, u32 n) { return text_of(out, cap, p, n, 0); }
