/* h264.c - what FFmpeg's H.264 decoder needs from the rest of FFmpeg, made small: memory with a limit, pictures that are used
 * again, and nothing where only other formats, other threads, hardware or messages would be served.
 * The order of the pictures is not looked at: the picture that goes in comes out. */
#include "config.h"
#include "libavutil/buffer.h"
#include "libavutil/cpu.h"
#include "libavutil/imgutils.h"
#include "libavutil/mem.h"
#include "libavutil/pixdesc.h"
#include "libavutil/video_enc_params.h"
#include "libavcodec/avcodec.h"
#include "libavcodec/codec_internal.h"
#include "libavcodec/internal.h"
#include "libavcodec/h264dec.h"
#include "libavcodec/threadframe.h"
#include "h264.h"
#if ARCH_ARM
__attribute__((returns_twice)) int h264_mark(int *);                             /* arm.S: setjmp and longjmp */
void h264_back(int *, int);
#else
#include <setjmp.h>
#define h264_mark setjmp
#define h264_back longjmp
#endif

void *ihu_alloc(size_t n);                              /* zeroed */
void ihu_free(void *p);
extern const FFCodec ff_h264_decoder;

/* ---- memory: every block is in a list, so that closing can free what an interrupted decoder has left ---- */
typedef struct block { struct block *next, **self; size_t n; void *raw; } block;
enum { ALIGN = 32, HEAD = (sizeof(block) + ALIGN - 1) & ~(ALIGN - 1) };
static block *blocks;
unsigned h264_used, h264_most;
#define BLOCK(p) ((block *)((uint8_t *)(p) - HEAD))

void *av_mallocz(size_t n)
{
  if (n > H264_ROOM || h264_used + n > H264_ROOM) return 0;
  uint8_t *raw = ihu_alloc(n + HEAD + ALIGN);
  if (!raw) return 0;
  block *b = (block *)(((uintptr_t)raw + ALIGN - 1) & ~(uintptr_t)(ALIGN - 1));
  b->raw = raw; b->n = n; b->next = blocks; b->self = &blocks;
  if (blocks) blocks->self = &b->next;
  blocks = b; h264_used += n;
  if (h264_used > h264_most) h264_most = h264_used;
  return (uint8_t *)b + HEAD;
}

void av_free(void *p)
{
  if (!p) return;
  block *b = BLOCK(p);
  *b->self = b->next;
  if (b->next) b->next->self = b->self;
  h264_used -= b->n; ihu_free(b->raw);
}

static int product(size_t a, size_t b, size_t *n) { return !__builtin_mul_overflow(a, b, n); }
void *av_malloc(size_t n) { return av_mallocz(n); }
void *av_malloc_array(size_t a, size_t b) { return product(a, b, &a) ? av_mallocz(a) : 0; }
void *av_calloc(size_t a, size_t b) { return av_malloc_array(a, b); }
void av_freep(void *at) { void *p; memcpy(&p, at, sizeof p); memset(at, 0, sizeof p); av_free(p); }

static void *larger(void *p, size_t n)                  /* the old block stays if there is no room */
{
  if (p && BLOCK(p)->n >= n) return p;
  void *q = av_mallocz(n);
  if (q && p) { memcpy(q, p, BLOCK(p)->n); av_free(p); }
  return q;
}

int av_reallocp_array(void *at, size_t a, size_t b)
{
  void *p, *q; memcpy(&p, at, sizeof p);
  if (!product(a, b, &a) || !(q = larger(p, a))) { av_freep(at); return AVERROR(ENOMEM); }
  memcpy(at, &q, sizeof q); return 0;
}

void *av_realloc_f(void *p, size_t a, size_t b)         /* the old block goes if there is no room */
{
  void *q = product(a, b, &a) ? larger(p, a) : 0;
  if (!q) av_free(p);
  return q;
}

void *av_fast_realloc(void *p, unsigned *size, size_t need)
{
  if (need <= *size) return p;
  need += need / 16 + 32; p = larger(p, need); *size = p ? need : 0;
  return p;
}

void av_fast_mallocz(void *at, unsigned *size, size_t need)
{
  void *p; memcpy(&p, at, sizeof p);
  if (p && need <= *size) return;
  av_freep(at); need += need / 16 + 32; p = av_mallocz(need); *size = p ? need : 0;
  memcpy(at, &p, sizeof p);
}
void av_fast_malloc(void *at, unsigned *size, size_t need) { av_fast_mallocz(at, size, need); }

void av_memcpy_backptr(uint8_t *to, int back, int n) { for (const uint8_t *from = to - back; n > 0; n--) *to++ = *from++; }

/* ---- counted buffers ---- */
struct AVBuffer { int refs, flags; void (*gone)(void *, uint8_t *); void *with; uint8_t *data; size_t size; };

AVBufferRef *av_buffer_create(uint8_t *data, size_t size, void (*gone)(void *, uint8_t *), void *with, int flags)
{
  AVBufferRef *r = av_mallocz(sizeof *r); AVBuffer *b = av_mallocz(sizeof *b);
  if (!r || !b) { av_free(r); av_free(b); return 0; }
  *b = (AVBuffer){1, flags, gone, with, data, size}; r->buffer = b; r->data = data; r->size = size;
  return r;
}
AVBufferRef *av_buffer_ref(const AVBufferRef *from)
{
  AVBufferRef *r = av_mallocz(sizeof *r);
  if (r) { *r = *from; r->buffer->refs++; }
  return r;
}
void av_buffer_unref(AVBufferRef **at)
{
  if (!at || !*at) return;
  AVBuffer *b = (*at)->buffer;
  av_freep(at);
  if (!--b->refs) { b->gone(b->with, b->data); av_free(b); }
}
int av_buffer_get_ref_count(const AVBufferRef *r) { return r->buffer->refs; }
int av_buffer_is_writable(const AVBufferRef *r) { return r->buffer->refs == 1; }

/* ---- pictures ---- */
static struct spare { struct spare *next; } *spares;    /* all of one size */
static size_t spare_size;

static void no_spares(void) { while (spares) { struct spare *s = spares; spares = s->next; av_free(s); } }
static void picture_gone(void *size, uint8_t *p)
{
  if ((size_t)size != spare_size) { av_free(p); return; }
  ((struct spare *)p)->next = spares; spares = (struct spare *)p;
}

int ff_thread_get_buffer(AVCodecContext *c, AVFrame *f, int flags)
{
  if (c->pix_fmt != AV_PIX_FMT_YUV420P || c->coded_width > H264_WIDEST || c->coded_height > H264_HIGHEST) return AVERROR_PATCHWELCOME;
  /* the prediction of chroma reads a row and some bytes more than it uses; a part outside the picture is put together in a
   * place of its own, so there are no borders here */
  int row = FFALIGN(FFMAX(c->coded_width, 64), 32), rows = FFALIGN(c->coded_height, 32) + 2, luma = row * rows + 32, chroma = row / 2 * (rows / 2) + 32;
  size_t size = luma + 2 * FFALIGN(chroma, 32);
  if (size != spare_size) { no_spares(); spare_size = size; }
  uint8_t *p = (uint8_t *)spares;
  if (p) spares = spares->next;
  else if (!(p = av_malloc(size))) return AVERROR(ENOMEM);
  f->buf[0] = av_buffer_create(p, size, picture_gone, (void *)size, 0);
  if (!f->buf[0]) { av_free(p); return AVERROR(ENOMEM); }
  f->data[0] = p; f->data[1] = p + FFALIGN(luma, 32); f->data[2] = f->data[1] + FFALIGN(chroma, 32);
  f->linesize[0] = row; f->linesize[1] = f->linesize[2] = row / 2;
  f->extended_data = f->data; f->width = c->coded_width; f->height = c->coded_height; f->format = c->pix_fmt;
  return 0;
}

AVFrame *av_frame_alloc(void)
{
  AVFrame *f = av_mallocz(sizeof *f);
  if (f) { f->format = -1; f->extended_data = f->data; }
  return f;
}
void av_frame_unref(AVFrame *f) { av_buffer_unref(&f->buf[0]); memset(f, 0, sizeof *f); f->format = -1; f->extended_data = f->data; }
void av_frame_free(AVFrame **f) { if (*f) { av_frame_unref(*f); av_freep(f); } }
int av_frame_ref(AVFrame *to, const AVFrame *from)
{
  *to = *from; to->extended_data = to->data; to->buf[0] = from->buf[0] ? av_buffer_ref(from->buf[0]) : 0;
  return !from->buf[0] || to->buf[0] ? 0 : AVERROR(ENOMEM);
}

int ff_thread_get_ext_buffer(AVCodecContext *c, ThreadFrame *f, int flags) { f->owner[0] = f->owner[1] = c; return ff_thread_get_buffer(c, f->f, flags); }
void ff_thread_release_ext_buffer(ThreadFrame *f) { f->owner[0] = f->owner[1] = 0; if (f->f) av_frame_unref(f->f); }
int ff_thread_ref_frame(ThreadFrame *to, const ThreadFrame *from) { to->owner[0] = from->owner[0]; to->owner[1] = from->owner[1]; return av_frame_ref(to->f, from->f); }
int ff_thread_replace_frame(ThreadFrame *to, const ThreadFrame *from) { ff_thread_release_ext_buffer(to); return ff_thread_ref_frame(to, from); }
void ff_thread_report_progress(ThreadFrame *f, int progress, int field) { }
void ff_thread_await_progress(const ThreadFrame *f, int progress, int field) { }
void ff_thread_finish_setup(AVCodecContext *c) { }
int ff_thread_can_start_frame(AVCodecContext *c) { return 1; }

/* ---- the kind of picture ---- */
static const AVPixFmtDescriptor planes_420 = {.name = "yuv420p", .nb_components = 3, .log2_chroma_w = 1, .log2_chroma_h = 1, .flags = AV_PIX_FMT_FLAG_PLANAR,
  .comp = {{0, 1, 0, 0, 8}, {1, 1, 0, 0, 8}, {2, 1, 0, 0, 8}}};
const AVPixFmtDescriptor *av_pix_fmt_desc_get(enum AVPixelFormat f) { return f == AV_PIX_FMT_YUV420P || f == AV_PIX_FMT_YUVJ420P ? &planes_420 : 0; }
int av_pix_fmt_get_chroma_sub_sample(enum AVPixelFormat f, int *x, int *y) { *x = *y = 1; return 0; }
const char *av_get_pix_fmt_name(enum AVPixelFormat f) { return "?"; }

int ff_get_format(AVCodecContext *c, const enum AVPixelFormat *list)
{
  /* full range has a name of its own (yuvj420p) and the same planes */
  for (; *list != AV_PIX_FMT_NONE; list++) if (*list == AV_PIX_FMT_YUV420P || *list == AV_PIX_FMT_YUVJ420P) return AV_PIX_FMT_YUV420P;
  return AVERROR_PATCHWELCOME;
}
int av_image_check_size(unsigned w, unsigned h, int level, void *log) { return w && h && w <= H264_WIDEST && h <= H264_HIGHEST ? 0 : AVERROR(EINVAL); }
int ff_set_sar(AVCodecContext *c, AVRational shape) { c->sample_aspect_ratio = shape; return 0; }
int av_reduce(int *a, int *b, int64_t n, int64_t d, int64_t most) { *a = 1; *b = 30; return 1; }     /* the frame rate, which nobody asks for */
/* names the parameter sets are checked with: a number that has one is known */
const char *av_color_primaries_name(enum AVColorPrimaries v) { return v < AVCOL_PRI_NB ? "?" : 0; }
const char *av_color_transfer_name(enum AVColorTransferCharacteristic v) { return v < AVCOL_TRC_NB ? "?" : 0; }
const char *av_color_space_name(enum AVColorSpace v) { return v < AVCOL_SPC_NB ? "?" : 0; }

int av_get_cpu_flags(void)
{
#if ARCH_ARM
  return AV_CPU_FLAG_ARMV5TE | AV_CPU_FLAG_ARMV6 | AV_CPU_FLAG_ARMV6T2 | AV_CPU_FLAG_VFP | AV_CPU_FLAG_VFPV3 | AV_CPU_FLAG_NEON;
#else
  return 0;
#endif
}

/* ---- supplemental information (SEI) never gets here: clusterdec.c leaves it out ---- */
void ff_h264_sei_uninit(H264SEIContext *s) { s->recovery_point.recovery_frame_cnt = -1; s->picture_timing.cpb_removal_delay = -1; }
int ff_h264_sei_decode(H264SEIContext *s, GetBitContext *g, const struct H264ParamSets *ps, void *log) { return 0; }
int ff_h264_sei_process_picture_timing(H264SEIPictureTiming *s, const SPS *sps, void *log) { return 0; }
const char *ff_h264_sei_stereo_mode(const H2645SEIFramePacking *s) { return 0; }
int ff_h2645_sei_ctx_replace(H2645SEI *to, const H2645SEI *from) { return 0; }
int ff_h2645_sei_to_frame(AVFrame *f, H2645SEI *s, enum AVCodecID id, AVCodecContext *c, const H2645VUI *v, unsigned luma, unsigned chroma, int seed) { return 0; }

/* ---- not used ---- */
void av_log(void *who, int level, const char *f, ...) { }
void av_log_once(void *who, int first, int then, int *state, const char *f, ...) { }
void avpriv_request_sample(void *who, const char *f, ...) { }
void avpriv_report_missing_feature(void *who, const char *f, ...) { }
int av_strerror(int e, char *s, size_t n) { if (n) *s = 0; return 0; }
const char *av_default_item_name(void *p) { return ""; }
char av_get_picture_type_char(enum AVPictureType t) { return '?'; }
int av_dict_set(AVDictionary **d, const char *k, const char *v, int flags) { return 0; }
int av_frame_copy_props(AVFrame *to, const AVFrame *from) { return 0; }
int av_frame_copy(AVFrame *to, const AVFrame *from) { return 0; }
AVFrameSideData *av_frame_get_side_data(const AVFrame *f, enum AVFrameSideDataType t) { return 0; }
void av_frame_remove_side_data(AVFrame *f, enum AVFrameSideDataType t) { }
void av_frame_side_data_free(AVFrameSideData ***s, int *n) { }
int ff_frame_new_side_data(const AVCodecContext *c, AVFrame *f, enum AVFrameSideDataType t, size_t n, AVFrameSideData **s) { if (s) *s = 0; return 0; }
int ff_frame_new_side_data_from_buf(const AVCodecContext *c, AVFrame *f, enum AVFrameSideDataType t, AVBufferRef **b) { return 0; }
void av_image_copy(uint8_t *const to[4], const int to_row[4], const uint8_t *const from[4], const int from_row[4], enum AVPixelFormat f, int w, int h) { }
uint8_t *av_packet_get_side_data(const AVPacket *p, enum AVPacketSideDataType t, size_t *n) { return 0; }
uint32_t av_timecode_get_smpte(AVRational r, int d, int h, int m, int s, int f) { return 0; }
char *av_timecode_make_smpte_tc_string2(char *b, AVRational r, uint32_t t, int d, int s) { *b = 0; return b; }
struct AVVideoEncParams *av_video_enc_params_create_side_data(AVFrame *f, enum AVVideoEncParamsType t, unsigned n) { return 0; }
int ff_h274_apply_film_grain(AVFrame *to, const AVFrame *from, H274FilmGrainDatabase *d, const AVFilmGrainParams *p) { return 0; }
int ff_hwaccel_frame_priv_alloc(AVCodecContext *c, void **p) { return 0; }
const AVProfile ff_h264_profiles[] = {{AV_PROFILE_UNKNOWN}};

/* ---- the decoder ---- */
static AVCodecContext *ctx;
static AVFrame *shown;
static AVPacket *packet;
static int dead;
#if ARCH_ARM
static int place[32];
#else
static jmp_buf place;
#endif

void ff_h264_stop(void) { h264_back(place, 1); }        /* config.h: FFmpeg's abort(), where it finds itself in a state that cannot be */

int h264_open(void)
{
  h264_close();
  ctx = av_mallocz(sizeof *ctx); shown = av_frame_alloc(); packet = av_mallocz(sizeof *packet);
  if (ctx) { ctx->priv_data = av_mallocz(ff_h264_decoder.priv_data_size); ctx->internal = av_mallocz(sizeof *ctx->internal); }
  if (!ctx || !shown || !packet || !ctx->priv_data || !ctx->internal) { h264_close(); return 0; }
  ctx->codec = &ff_h264_decoder.p; ctx->codec_id = AV_CODEC_ID_H264; ctx->codec_type = AVMEDIA_TYPE_VIDEO;
  ctx->pix_fmt = ctx->sw_pix_fmt = AV_PIX_FMT_NONE; ctx->thread_count = 1;
  ctx->flags = AV_CODEC_FLAG_LOW_DELAY | AV_CODEC_FLAG_OUTPUT_CORRUPT;     /* what is whole is decided here, not by the way the stream began */
  ctx->err_recognition = AV_EF_EXPLODE;
  H264Context *h = ctx->priv_data;
  h->x264_build = -1; h->noref_gray = 1; h->enable_er = 0;
  if (h264_mark(place) || ff_h264_decoder.init(ctx) < 0) { h264_close(); return 0; }
  return 1;
}

static int whole(const H264Context *h)
{
  for (int y = 0; y < h->mb_height; y++) for (int x = 0; x < h->mb_width; x++) if (h->slice_table[y * h->mb_stride + x] == 0xFFFF) return 0;
  for (int i = 0; i < H264_MAX_PICTURE_COUNT; i++) if (h->DPB[i].f->buf[0] && h->DPB[i].invalid_gap) return 0;     /* pictures are missing before this one */
  return 1;
}

int h264_decode(const unsigned char *p, int n, h264_picture *out)
{
  if (!ctx || dead) return -1;
  if (h264_mark(place)) { dead = 1; return -1; }
  H264Context *h = ctx->priv_data;
  int got = 0;
  av_frame_unref(shown);
  packet->data = (uint8_t *)p; packet->size = n; ctx->has_b_frames = 0;
  if (ff_h264_decoder.cb.decode(ctx, shown, &got, packet) < 0) return -1;
  const H264Picture *c = h->cur_pic_ptr;
  if (!c || !c->f->buf[0] || h->picture_structure != PICT_FRAME || !whole(h)) return -1;
  const AVFrame *f = c->f;
  int x = h->crop_left, y = h->crop_top;
  *out = (h264_picture){f->data[0] + y * f->linesize[0] + x, f->data[1] + (y >> 1) * f->linesize[1] + (x >> 1), f->data[2] + (y >> 1) * f->linesize[2] + (x >> 1),
                        f->linesize[0], f->linesize[1], ctx->width, ctx->height};
  return 1;
}

void h264_forget(void)
{
  if (!ctx || dead) return;
  if (h264_mark(place)) { dead = 1; return; }
  av_frame_unref(shown); ff_h264_decoder.flush(ctx);
}

int h264_dead(void) { return dead; }

void h264_close(void)
{
  while (blocks) av_free((uint8_t *)blocks + HEAD);
  spares = 0; spare_size = 0; ctx = 0; shown = 0; packet = 0; dead = 0; h264_used = 0;
}
