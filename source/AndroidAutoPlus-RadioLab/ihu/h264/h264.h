/* h264.h - FFmpeg's H.264 decoder (third_party/ffmpeg) without the rest of FFmpeg: h264.c is what stands between them.
 * One decoder, used by one thread. It asks for memory with ihu_alloc and gives it back with ihu_free, never more than H264_ROOM. */
#pragma once
enum { H264_ROOM = 32 << 20, H264_WIDEST = 1920, H264_HIGHEST = 1088, H264_PADDING = 64, H264_STACK_PAGES = 12 };
typedef struct { const unsigned char *y, *u, *v; int y_row, uv_row, w, h; } h264_picture;
int h264_open(void);                                    /* 1 = ready */
int h264_decode(const unsigned char *p, int n, h264_picture *out);     /* one picture's NAL units with start codes, H264_PADDING zero bytes after them. 1 = out is it, whole; -1 = it is not */
void h264_forget(void);                                 /* the pictures so far; what comes next is a key frame. The parameter sets stay */
int h264_dead(void);                                    /* 1 = it stopped in the middle of something: close it and open it again */
void h264_close(void);
extern unsigned h264_used, h264_most;                   /* bytes: now, and the most there have been */
