/* cluster_stub.c - for tests/emulate.py: the driver display's decoder and surface are functions written there, found by their names */
#include "cluster.h"

#define CALL(name) ((int (*)())(void *)GetProcAddressW(LoadLibraryW(L"cluster_test.dll"), L##name))
int clusterdec_open(void) { return CALL("test_dec_open")(); }
int clusterdec_push(const u8 *p, u32 n, cluster_picture *out)
{
  static const u8 planes[3];
  out->y = planes; out->u = planes + 1; out->v = planes + 2; out->y_row = 832; out->uv_row = 416; out->w = 800; out->h = 480;
  return CALL("test_dec_push")(p, n);
}
void clusterdec_close(void) { CALL("test_dec_close")(); }
int clusterout_open(void) { return CALL("test_out_open")(); }
int clusterout_draw(const cluster_picture *p, int x, int y, int w, int h) { return p->w == 800 && p->h == 480 && CALL("test_out_draw")(x, y, w, h); }
void clusterout_close(void) { CALL("test_out_close")(); }
void clusterout_dare(void) { }
int clusterout_held(void) { return 0; }
