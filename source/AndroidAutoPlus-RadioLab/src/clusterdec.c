/* clusterdec.c - the second video, the map on the driver display, decoded on the processor: an IHU 3.0 has one decoder, and the
 * main picture has it. The decoder is FFmpeg's (third_party/ffmpeg, put together in ihu/h264).
 *
 * Out comes the picture that went in, at once: a phone sends them in the order they are shown. A picture that is not whole, or
 * comes after one that is missing, is never shown; from there on everything is left out until the next key frame. */
#include "cluster.h"
#include "../ihu/h264/h264.h"

enum { NAL_SLICE = 1, NAL_KEY = 5, NAL_SPS = 7, NAL_PPS = 8, MOST = 1 << 20, SETS = 1024 };
static u8 *in;                                         /* what the decoder is given: a copy, with zero bytes after it */
static u32 in_room;
static u8 sets[SETS + H264_PADDING];                   /* the newest parameter sets, for a decoder that had to be opened again */
static u32 sets_n;
static int ready, waiting, broken;                     /* waiting: for a key frame */

static u32 start_code(const u8 *p, u32 n, u32 at)      /* where the next 00 00 01 is, or n */
{
  for (; at + 3 <= n; at++) {
    if (p[at + 2] > 1) at += 2;
    else if (!p[at] && !p[at + 1] && p[at + 2] == 1) return at;
  }
  return n;
}

int clusterdec_open(void)
{
  clusterdec_close();
  touch_stack(H264_STACK_PAGES);
  ready = h264_open(); waiting = 1;
  if (!ready) LOGE("cluster: no memory for the decoder");
  return ready;
}

void clusterdec_close(void)
{
  if (ready) LOG("cluster: decoder closed, it had %u kB at most, %d broken", h264_most >> 10, broken);
  h264_close(); ihu_free(in);
  in = 0; in_room = sets_n = 0; ready = waiting = broken = 0; h264_most = 0;
}

static int failed(const char *why)
{
  if (!broken++) LOG("cluster: %s, waiting for a key frame", why);
  waiting = 1;
  if (!h264_dead()) { h264_forget(); if (!h264_dead()) return -1; }
  LOGE("cluster: the decoder stopped, opening it again");
  ready = h264_open();
  h264_picture none;
  if (ready && sets_n) h264_decode(sets, (int)sets_n, &none);     /* no picture in it: always -1 */
  return -1;
}

int clusterdec_push(const u8 *p, u32 n, cluster_picture *out)
{
  if (!ready) return -1;
  if (n > MOST) return failed("a picture of more than 1 MB");
  if (n + H264_PADDING > in_room) {
    ihu_free(in);
    in_room = n + n / 2 + 65536; in = ihu_alloc(in_room);
    if (!in) { in_room = 0; return failed("no memory"); }
  }
  /* only what makes a picture goes on: no supplemental information, no delimiters */
  u32 fill = 0, set = 0; int slices = 0, key = 0, other = 0;
  for (u32 at = start_code(p, n, 0), end; at < n; at = end) {
    end = start_code(p, n, at + 3);
    if (at + 3 >= n) break;
    int kind = p[at + 3] & 31;
    if (kind == NAL_SLICE) other = 1;
    else if (kind == NAL_KEY) key = 1;
    else if (kind != NAL_SPS && kind != NAL_PPS) continue;
    if (kind == NAL_SLICE || kind == NAL_KEY) slices++;
    else if (end - at <= SETS - (set = kind == NAL_SPS ? 0 : set ? set : sets_n)) {     /* a new SPS begins the collection anew */
      memcpy(sets + set, p + at, end - at); sets_n = set += end - at; memset(sets + sets_n, 0, H264_PADDING);
    }
    memcpy(in + fill, p + at, end - at); fill += end - at;
  }
  if (!fill) return n ? 0 : -1;
  memset(in + fill, 0, H264_PADDING);
  h264_picture got;
  if (!slices) { h264_decode(in, (int)fill, &got); if (h264_dead()) return failed("bad parameter sets"); return 0; }
  if (waiting && (!key || other)) return -1;
  if (h264_decode(in, (int)fill, &got) != 1) return failed("a broken picture");
  waiting = 0;
  *out = (cluster_picture){got.y, got.u, got.v, got.y_row, got.uv_row, got.w, got.h};
  return 1;
}
