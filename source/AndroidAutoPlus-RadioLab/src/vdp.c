/* vdp.c - the H.264 decoder of an IHU 3.0, for units without libomxr_core.dll (video.c asks for that first).
 *
 * The 3.0 decodes on a second processor. Two drivers lead to it: VDP1: owns the video memory and shows it to the program that asks,
 * and CPM1: carries messages. What is said to them, and in which order, was read out of the unit's DecoderFilterH264.dll;
 * tests/vdp_same.py lets that DLL and this file do the same work and compares every word.
 *
 *   a picture's pieces (NAL units, without start codes) -> ring in the video memory, a list of {length, address} beside it
 *   -> "decode" with a place in that list -> numbers of the picture buffers that are ready
 *
 * A picture: brightness, then U and V in pairs from the next multiple of 32 lines on; a row is always 2048 bytes.
 * VDP1: lets in one program at a time: while the car itself shows a film or a phone, this fails, and says so. */
#include "unit.h"

enum { VDP_BASE = 0x13D7, VDP_SIZE = 0x13D8, VDP_MAP = 0x13DC, VDP_UNMAP = 0x13DE };
enum { CPM_SEND = 1, CPM_ANSWER = 2, TASK = 0x41 };
enum { OPEN = 0x4104, DECODE = 0x4105, CLOSE = 0x4107, STREAM = 0x4108 };     /* STREAM + 0..3: "tell me when this piece of the ring is free" */
enum { NO_STREAM = -2, ROW = 2048, PIECES = 4, FRAMES = 33 };

static HANDLE vdp = INVALID_HANDLE_VALUE, cpm = INVALID_HANDLE_VALUE, answer, freed[PIECES];
static wchar_t answer_name[50], freed_name[PIECES][50];
static u32 phys, all, handle, frame_n, frame[FRAMES], list_at, list_n, ring_at, ring_n;     /* addresses as the other processor sees them */
static u8 *mem;
static u32 list_put, ring_put, order, height;
static struct { u32 order, waiting, first, last; } piece[PIECES];
static struct { u32 frame, fields, x, matrix, y; } ready[FRAMES];
static u32 ready_n, ready_got, told;
static int busy;

/* A program that ends with the decoder open leaves it open on the second processor: one unit took pictures at half their width after that, and
 * restarted. So a file says "open" for as long as it is, in \Temp, which is memory and empty after a restart. If it is there before the decoder is
 * opened, a program has died with it since the unit started, this one or another, and the decoder is left alone until the unit has restarted. */
static void left_open(int on)
{
  if (!on) { DeleteFileW(LEFT_OPEN); return; }
  HANDLE h = CreateFileW(LEFT_OPEN, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}
typedef char ready_check[sizeof ready == 660 ? 1 : -1];

#define VIRT(p) (mem + ((p) - phys))
static int inside(u32 a, u32 n) { return a >= phys && a - phys <= all && n <= all - (a - phys); }

static int vdp_word(u32 code, u32 *v)
{
  DWORD got = 0;
  *v = 0;
  if (DeviceIoControl(vdp, code, 0, 0, v, 4, &got, 0)) return 1;
  LOGE("[vdp] VDP1: refuses %x, error %u", code, GetLastError());
  return 0;
}

/* ---- messages ---- */
static int send(u32 *m, u32 what, const wchar_t *event, const void *in, u32 n)
{
  DWORD got = 0;
  m[0] = TASK; m[1] = what; m[2] = (u32)event; m[3] = 1; m[4] = 1; m[5] = (u32)in; m[6] = n;
  if (DeviceIoControl(cpm, CPM_SEND, m, 28, 0, 0, &got, 0)) return 1;
  LOGE("[vdp] message %x is not taken, error %u", what, GetLastError());
  return 0;
}

static int fetch(u32 *m, void *out, u32 n)
{
  DWORD got = 0;
  u32 a[6] = { 0, 0, 0, 0, (u32)out, n };
  if (DeviceIoControl(cpm, CPM_ANSWER, m, 28, a, 24, &got, 0)) return 1;
  LOGE("[vdp] no answer to %x can be had, error %u", m[1], GetLastError());
  return 0;
}

static int ask(u32 what, const void *in, u32 n, void *out, u32 out_n)
{
  u32 m[7];
  if (!send(m, what, answer_name, in, n)) return 0;
  if (WaitForSingleObject(answer, 1000)) { LOGE("[vdp] no answer to %x within a second", what); return 0; }
  return fetch(m, out, out_n);
}

/* ---- the ring ---- */
static void look_for_freed(void)
{
  for (u32 i = 0; i < PIECES; i++) {
    u32 m[7] = { TASK, STREAM + i, (u32)freed_name[i], 1, 1, 0, 0 }, r = 0;
    if (!freed[i] || WaitForSingleObject(freed[i], 0)) continue;
    fetch(m, &r, 4);
    memset(&piece[i], 0, sizeof piece[i]);
  }
}

/* the oldest piece still in use, or -1 */
static int oldest(void)
{
  int k = -1;
  for (int i = 0; i < PIECES; i++) if (piece[i].order && (k < 0 || piece[i].order < piece[k].order)) k = i;
  return k;
}

/* waits until nothing in use lies in [from, from + n) of the ring or, if list is set, of the list */
static int wait_free(int list, u32 from, u32 n)
{
  for (u32 t = GetTickCount(); ; Sleep(2)) {
    look_for_freed();
    int k = oldest();
    u32 at = k < 0 ? list ? list_n : ring_n : list ? piece[k].first : ((u32 *)VIRT(list_at))[2 * piece[k].first + 1] - ring_at;
    if (at < from || at >= from + n) return 1;
    if (GetTickCount() - t > 1000) { LOGE("[vdp] the %s is not given back", list ? "list" : "ring"); return 0; }
  }
}

/* the next start code: where it begins, n if there is none; *len is its length */
static u32 start_code(const u8 *p, u32 n, u32 *len)
{
  u32 zeros = 0;
  *len = 0;
  for (u32 i = 0; i < n; i++) {
    if (!p[i]) { zeros++; continue; }
    if (p[i] == 1 && zeros >= 2) { *len = zeros + 1; return i - zeros; }
    zeros = 0;
  }
  return n;
}

static u32 used, count, begin;                         /* of the picture being put in */
static int put_pieces(const u8 *p, u32 n)
{
  u32 at, len, next;
  if (!n) return 1;
  if (start_code(p, n, &len) || !len) { LOGE("[vdp] a picture without a start code"); return 0; }
  for (at = len; at < n; at += next + len) {
    next = start_code(p + at, n - at, &len);
    if (!next) { LOGE("[vdp] an empty piece in a picture"); return 0; }
    if (count >= list_n) { LOGE("[vdp] a picture in more than %u pieces", list_n); return 0; }
    if (list_put >= list_n) {                          /* the end of the list: what belongs to this picture moves to its start */
      u32 k = list_n - begin;
      if (k && !wait_free(1, 0, k)) return 0;
      for (u32 i = 0; i < 2 * k; i++) ((volatile u32 *)VIRT(list_at))[i] = ((volatile u32 *)VIRT(list_at))[2 * begin + i];
      list_put = k; begin = 0;
    }
    if (!wait_free(1, list_put, 1)) return 0;
    if (ring_put + next >= ring_n) {                   /* a piece is never cut: it goes to the start */
      if (!wait_free(0, ring_put, ring_n - ring_put)) return 0;
      used += ring_n - ring_put; ring_put = 0;
    }
    if (used + next > ring_n) { LOGE("[vdp] a picture larger than the ring, %u bytes", ring_n); return 0; }
    if (!wait_free(0, ring_put, next)) return 0;
    copy_fast(VIRT(ring_at + ring_put), p + at, next);
    volatile u32 *e = (volatile u32 *)VIRT(list_at) + 2 * list_put;
    e[1] = ring_at + ring_put; e[0] = next;
    list_put++; count++; ring_put += next; used += next;
  }
  return 1;
}

/* one picture, or the stream's settings and the picture after them */
int vdp_give(const u8 *a, u32 an, const u8 *b, u32 bn)
{
  int k = -1;
  for (u32 t = GetTickCount(); k < 0; ) {
    look_for_freed();
    for (int i = 0; i < PIECES && k < 0; i++) if (!piece[i].order) k = i;
    if (k >= 0) break;
    if (GetTickCount() - t > 1000) { LOGE("[vdp] none of the last pictures has been taken"); return 0; }
    Sleep(2);
  }
  used = count = 0; begin = list_put;
  if (!put_pieces(a, an) || !put_pieces(b, bn) || !count) return 0;
  piece[k].first = begin; piece[k].last = list_put - 1; piece[k].waiting = 1; piece[k].order = ++order;
  return 1;
}

/* 1: a picture, 0: none now, -1: the decoder has given up. It is valid until the next call. */
int vdp_next(const u8 **y, const u8 **uv, u32 *row)
{
  static struct { int error; u32 n; u8 list[660]; u32 more, x, text[16], code, y; } r;
  typedef char r_check[sizeof r == 0x2EC ? 1 : -1];
  (void)sizeof(r_check);
  if (ready_got >= ready_n) {
    u32 in[6] = { handle, 0, 0, 0, 1, 0 };             /* 1: give every picture at once. The unit's own player asks for that too */
    int k = -1;
    look_for_freed();
    for (int i = 0; i < PIECES; i++) if (piece[i].waiting && (k < 0 || piece[i].order < piece[k].order)) k = i;
    if (k >= 0) {
      u32 m[7];
      in[1] = (u32)k; in[2] = piece[k].last - piece[k].first + 1; in[3] = list_at + 8 * piece[k].first;
      piece[k].waiting = 0;
      if (!send(m, STREAM + (u32)k, freed_name[k], 0, 0)) return -1;
    }
    memset(&r, 0, sizeof r);
    if (!ask(DECODE, in, sizeof in, &r, sizeof r)) return -1;
    if (r.code && told < 40) { told++; LOGD("[vdp] the decoder remarks %x: %x %x %x %x", r.code, r.text[0], r.text[1], r.text[2], r.text[3]); }
    if (r.error == NO_STREAM) return 0;
    if (r.error || r.n > FRAMES) { LOGE("[vdp] decoding fails: %d, %u pictures, code %x", r.error, r.n, r.code); return -1; }
    ready_got = 0; ready_n = r.n;
    memcpy(ready, r.list, sizeof ready);
    if (!r.n) return 0;
  }
  u32 f = ready[ready_got].frame, lines = (height + 31) & ~31u;
  if (told < 3) { told++; LOGD("[vdp] picture in buffer %u: fields %u, matrix %u, %x %x", f, ready[ready_got].fields, ready[ready_got].matrix, ready[ready_got].x, ready[ready_got].y); }
  ready_got++;
  if (f >= frame_n || !inside(frame[f], ROW * lines * 3 / 2)) { LOGE("[vdp] a picture in buffer %u of %u, which cannot be", f, frame_n); return -1; }
  *y = VIRT(frame[f]); *uv = *y + ROW * lines; *row = ROW;
  return 1;
}

/* This memory is not cached, and may not be read at odd addresses: whole lines of 64 bytes at once, and the shift afterwards. */
void *vdp_copy(void *to, const void *from, size_t n)
{
  static u8 line[ROW + 128] __attribute__((aligned(64)));
  u32 off = (u32)from & 63, k = (off + n + 63) / 64;
  const u8 *s = (const u8 *)from - off;
  u8 *d = line;
  if (off + n > ROW + 64) return 0;
  __asm__ volatile("1: vldmia %0!, {d0-d7}\n subs %2, %2, #1\n vstmia %1!, {d0-d7}\n bne 1b" : "+r"(s), "+r"(d), "+r"(k) : : "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "cc", "memory");
  return copy_fast(to, line + off, n);
}

/* ---- beginning and end ---- */
void vdp_close(void)
{
  u32 in[2] = { handle, 0 }, r[2] = { 0, 0 };
  DWORD got;
  if (handle && cpm != INVALID_HANDLE_VALUE) { int ok = ask(CLOSE, in, 8, r, 8); LOG("[vdp] closed: %s, %x", ok ? "answered" : "no answer", r[0]); if (ok) left_open(0); }
  handle = 0;
  if (cpm != INVALID_HANDLE_VALUE) CloseHandle(cpm);
  if (mem) DeviceIoControl(vdp, VDP_UNMAP, 0, 0, 0, 0, &got, 0);
  if (vdp != INVALID_HANDLE_VALUE) CloseHandle(vdp);
  cpm = vdp = INVALID_HANDLE_VALUE; mem = 0;
  if (answer) CloseHandle(answer);
  answer = 0;
  for (int i = 0; i < PIECES; i++) { if (freed[i]) CloseHandle(freed[i]); freed[i] = 0; }
}

static int open_all(int w, int h, int fps)
{
  static u32 r[60];
  typedef char r_check[sizeof r == 0xF0 ? 1 : -1];
  (void)sizeof(r_check);
  static int told;
  u32 at = 0;
  if (ihu_file_exists(LEFT_OPEN)) { busy = 1; if (!(told & 1)) LOGE("[vdp] a program has ended with the decoder open: it is left alone until the unit has restarted"); told |= 1; return 0; }
  /* The unit's own decoder library answers to events of these names. Are they there already, then it is at work in another program, the car's own
   * Android Auto or its film player, and two that listen to one name take each other's answers: nothing is opened. */
  wsprintfW(answer_name, L"AVCDECResEvent");
  SetLastError(0);
  if (!(answer = CreateEventW(0, 0, 0, answer_name))) return 0;
  if (GetLastError() == 183) { busy = 1; if (!(told & 2)) LOGE("[vdp] the car's own decoder is at work (its events are there): it is left alone until it has let go"); told |= 2; return 0; }
  told &= ~2;
  cpm = CreateFileW(L"CPM1:", 0xC0000000u, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  if (cpm == INVALID_HANDLE_VALUE) { LOGE("[vdp] CPM1: cannot be opened, error %u", GetLastError()); return 0; }
  for (int i = 0; i < PIECES; i++) { wsprintfW(freed_name[i], L"AVCDECStreamEvent%d", i); if (!(freed[i] = CreateEventW(0, 0, 0, freed_name[i]))) return 0; }
  vdp = CreateFileW(L"VDP1:", 0xC0000000u, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  if (vdp == INVALID_HANDLE_VALUE) { busy = 1; LOGE("[vdp] VDP1: cannot be opened, error %u: the car itself may be showing something", GetLastError()); return 0; }
  if (!vdp_word(VDP_BASE, &phys) || !vdp_word(VDP_MAP, &at) || !vdp_word(VDP_SIZE, &all)) return 0;
  mem = (u8 *)at;
  LOG("[vdp] %u kB of video memory, %x, here at %x", all >> 10, phys, at);
  if (!mem || !all || all > 0x20000000u) return 0;

  u32 in[7] = { phys, all, (u32)w, (u32)h, (u32)fps, 0, 1 };
  memset(r, 0, sizeof r);
  left_open(1);
  if (!ask(OPEN, in, sizeof in, r, sizeof r)) return 0;                  /* no answer: whether it is open is not known, and the file stays */
  if (r[0]) left_open(0);
  LOG("[vdp] opened for %dx%d: %d, handle %x, %u buffers, %x %x, first at %x; list %u at %x, ring %u at %x; code %x", w, h, (int)r[0], r[1], r[2], r[3], r[4], r[5], r[38], r[39], r[40], r[41], r[58]);
  if (r[0]) return 0;
  handle = r[1]; frame_n = r[2]; list_n = r[38]; list_at = r[39]; ring_n = r[40]; ring_at = r[41];
  if (!frame_n || frame_n > FRAMES || !list_n || list_n > 0x100000 || !ring_n || (list_at & 3) || !inside(list_at, 8 * list_n) || !inside(ring_at, ring_n)) { LOGE("[vdp] these numbers cannot be"); return 0; }
  for (u32 i = 0; i < frame_n; i++) if ((r[5 + i] & 63) || !inside(frame[i] = r[5 + i], ROW * (((u32)h + 31) & ~31u) * 3 / 2)) { LOGE("[vdp] buffer %u at %x cannot be", i, r[5 + i]); return 0; }
  return 1;
}

/* 1: it runs, 0: it does not, -1: somebody else has it */
int vdp_open(int w, int h, int fps)
{
  busy = 0;
  list_put = ring_put = order = ready_n = ready_got = told = handle = 0;
  height = (u32)h;
  memset(piece, 0, sizeof piece);
  if (w > ROW) { LOGE("[vdp] %d points are too many", w); return 0; }
  if (open_all(w, h, fps)) return 1;
  vdp_close();
  return -busy;
}
