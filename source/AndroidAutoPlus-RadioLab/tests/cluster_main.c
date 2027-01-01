/* cluster_main.c - src/clusterdec.c on its own, for tests/cluster_test.py.
 * On the unit's processor the program only says where the three functions are. On the PC it reads a file of pictures (their length,
 * four bytes, before each) and says for each what came out; with a number after the file it damages them for that many seconds. */
#include "../src/cluster.h"
#include "../ihu/h264/h264.h"
void log_line(int level, const char *f, ...) { }
void touch_stack(int pages) { }

#ifdef __arm__
int ihu_main(void)
{
  static const void *const table[] = { (void *)clusterdec_open, (void *)clusterdec_push, (void *)clusterdec_close, &h264_most, &h264_used };
  return (int)table;
}
#else
#undef memcpy
#undef memset
int printf(const char *, ...); void *malloc(size_t); void *calloc(size_t, size_t); void free(void *); typedef struct file file;
file *fopen(const char *, const char *); size_t fread(void *, size_t, size_t, file *); int atoi(const char *); long long _time64(long long *);
int fflush(file *);
static long blocks;
void *ihu_alloc(size_t n) { blocks++; return calloc(1, n); }
void ihu_free(void *p) { if (p) blocks--; free(p); }

static u32 sum(const cluster_picture *c)               /* Adler-32 of the three planes */
{
  u32 a = 1, b = 0;
  for (int k = 0; k < 3; k++) {
    const u8 *p = k == 0 ? c->y : k == 1 ? c->u : c->v; int row = k ? c->uv_row : c->y_row, w = k ? (c->w + 1) / 2 : c->w, h = k ? (c->h + 1) / 2 : c->h;
    for (int y = 0; y < h; y++, p += row) for (int x = 0; x < w; x++) { a = (a + p[x]) % 65521; b = (b + a) % 65521; }
  }
  return b << 16 | a;
}

static u32 seed = 1;
static u32 any(u32 n) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed % n; }

int main(int argc, char **argv)
{
  static u8 all[64 << 20]; static u32 at[100000], len[100000]; int n = 0;
  file *f = fopen(argv[1], "rb"); size_t have = f ? fread(all, 1, sizeof all, f) : 0;
  for (size_t p = 0; p + 4 <= have; p += 4 + len[n++]) { memcpy(&len[n], all + p, 4); at[n] = (u32)p + 4; }
  cluster_picture c;
  if (argc < 3) {
    if (!clusterdec_open()) return 1;
    for (int i = 0; i < n; i++) { int r = clusterdec_push(all + at[i], len[i], &c); printf("%d %d %d %08x\n", r, r == 1 ? c.w : 0, r == 1 ? c.h : 0, r == 1 ? sum(&c) : 0); }
    unsigned most = h264_most; clusterdec_close();
    printf("most %u left %ld\n", most, blocks); return 0;
  }
  /* damage: bits turned, pieces cut out or put in, pictures dropped, cut short or mixed up. A good key frame afterwards must work */
  long long end = _time64(0) + atoi(argv[2]); unsigned rounds = 0, good = 0, bad = 0, most = 0; u32 total = 0;
  if (argc > 3) seed = (u32)atoi(argv[3]);
  while (_time64(0) < end) {
    if (!clusterdec_open()) return 2;
    for (int k = 0, i = 0, r = 1; k < 40; k++) {
      i = r < 0 && any(8) ? 0 : any(8) ? (i + 1) % n : (int)any(n);     /* after a broken one the key frame, or nothing would get to the decoder */
      u32 m = len[i]; u8 *p = malloc(m + 4096);     /* exactly as long as said, or nearly: a reading past it shows with a checker */
      memcpy(p, all + at[i], m);
      switch (r < 0 ? any(24) : any(9)) {
      case 0: for (u32 j = 1 + any(20); j--; ) p[any(m)] ^= 1 << any(8); break;
      case 1: m = any(m + 1); break;
      case 2: { u32 a = any(m), l = any(m - a) + 1; memmove(p + a, p + a + l, m - a - l); m -= l; break; }
      case 3: { u32 j = any(m); for (u32 l = any(200); l-- && j < m; j++) p[j] = (u8)any(256); break; }
      case 4: for (u32 j = 1 + any(6); j--; ) p[any(m < 60 ? m : 60)] = (u8)any(256); break;     /* the parameter sets and the slice's head */
      }
      r = clusterdec_push(p, m, &c);
      if (r == 1) { if (!(good++ % 32)) total += sum(&c); } else if (r < 0) bad++;
      free(p);
    }
    int r = clusterdec_push(all + at[0], len[0], &c);
    if (r != 1) { printf("round %u: the key frame gives %d\n", rounds, r); return 3; }
    if (h264_most > most) most = h264_most;
    clusterdec_close(); rounds++;
    if (blocks) { printf("round %u: %ld blocks left\n", rounds, blocks); return 4; }
  }
  printf("rounds %u good %u bad %u most %u kB (%x)\n", rounds, good, bad, most >> 10, total);
  return 0;
}
#endif
