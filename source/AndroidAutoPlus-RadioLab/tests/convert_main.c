/* convert_main.c - src/convert.c and the painting of src/clusterout.c for the unit's processor, for tests/convert.py: it only says where they are */
#include "../src/clusterout.c"

static void copy(void *to, const void *from, size_t n) { u32 *a = to; const u32 *b = from; for (; n >= 4; n -= 4) *a++ = *b++; }
static void *copies(void *to, const void *from, size_t n) { copy(to, from, n); return to; }
void *(*copy_fast)(void *, const void *, size_t) = copies;
const wchar_t *g_data, *g_app;
void log_line(int level, const char *f, ...) { (void)level; (void)f; }
void log_flush(void) { }
void strip_row(int y, u32 *l, int from, int to) { (void)y; (void)l; (void)from; (void)to; }
HANDLE dll_load(const char *n) { (void)n; return 0; }
void *dll_function(HANDLE d, const char *n) { (void)d; (void)n; return 0; }

static u8 planes[800 * 480 * 3 / 2], seen[BYTES];
static void picture(int left, int width)               /* the part of 800x480 from `left` on, `width` wide */
{
  cluster_picture p = { planes, planes + 800 * 480, planes + 800 * 480 * 5 / 4, 800, 400, 800, 480 };
  if (!tables) make_tables();
  lay_out(&p, left, 0, width, 480);
  paint(&p, seen, 0);
}
int ihu_main(void)
{
  static const void *const table[] = { (void *)row_to_bgra, (void *)picture, planes, seen, 0 };
  return (int)table;
}
